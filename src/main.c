// Playload native player: the original Playload engine in QuickJS, shown with SDL2.
// Runs on Linux desktops and on handhelds such as the Powkiddy RGB30.
#include <SDL.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <zlib.h>

#include "ay.h"
#include "host_bundle.h"
#include "quickjs.h"

#define W 160
#define H 144
#define MAX_SOURCE (1024 * 1024)
#define MAX_GAMES 512

static const Uint32 palette[8] = {0x000000, 0x55415f, 0x646964, 0xd77355,
                                  0x508cd7, 0x64b964, 0xe6c86e, 0xdcf5ff};

// ---------------------------------------------------------------- utilities

static char *read_file(const char *path, size_t *length) {
  FILE *file = fopen(path, "rb");
  if (!file) return NULL;
  size_t capacity = 4096, size = 0;
  char *data = malloc(capacity + 1);
  size_t got;
  while ((got = fread(data + size, 1, capacity - size, file)) > 0) {
    size += got;
    if (size > MAX_SOURCE * 4) break;
    if (size == capacity) data = realloc(data, (capacity *= 2) + 1);
  }
  fclose(file);
  data[size] = 0;
  if (length) *length = size;
  return data;
}

static int b64url_value(int c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '-' || c == '+') return 62;
  if (c == '_' || c == '/') return 63;
  return -1;
}

// Decode a Playload share link (…#v1.<base64url deflate-raw>) into UTF-8 source.
static char *decode_url(const char *text, char *error, size_t error_size) {
  const char *hash = strstr(text, "#v1.");
  int skip = 4;
  if (!hash) {
    hash = strstr(text, "#1.");
    skip = 3;
  }
  if (!hash) {
    snprintf(error, error_size, "No #v1. game data in link");
    return NULL;
  }
  const char *body = hash + skip;
  size_t n = 0;
  while (b64url_value((unsigned char)body[n]) >= 0) n++;
  unsigned char *bytes = malloc(n * 3 / 4 + 4);
  size_t count = 0;
  unsigned bits = 0;
  int have = 0;
  for (size_t i = 0; i < n; i++) {
    bits = (bits << 6) | (unsigned)b64url_value((unsigned char)body[i]);
    have += 6;
    if (have >= 8) {
      have -= 8;
      bytes[count++] = (bits >> have) & 0xff;
    }
  }

  char *out = malloc(MAX_SOURCE + 1);
  z_stream stream = {0};
  stream.next_in = bytes;
  stream.avail_in = (uInt)count;
  stream.next_out = (Bytef *)out;
  stream.avail_out = MAX_SOURCE;
  int ok = inflateInit2(&stream, -15) == Z_OK;
  int result = ok ? inflate(&stream, Z_FINISH) : Z_STREAM_ERROR;
  size_t length = stream.total_out;
  if (ok) inflateEnd(&stream);
  free(bytes);
  if (result != Z_STREAM_END) {
    snprintf(error, error_size, "Broken game data in link");
    free(out);
    return NULL;
  }
  out[length] = 0;
  return out;
}

// A game file holds JavaScript source, or a share link (.txt/.url files, or any
// file whose first non-space text looks like a link).
static char *load_game_text(const char *text, char *error, size_t error_size) {
  const char *p = text;
  while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
  if (!strncmp(p, "http", 4) || *p == '#' || !strncmp(p, "kitao.dev", 9))
    return decode_url(p, error, error_size);
  return strdup(text);
}

static char *load_game(const char *path_or_url, char *error, size_t error_size) {
  if (strstr(path_or_url, "#v1.") || strstr(path_or_url, "#1."))
    if (access(path_or_url, R_OK) != 0) return decode_url(path_or_url, error, error_size);
  char *text = read_file(path_or_url, NULL);
  if (!text) {
    snprintf(error, error_size, "Cannot read %s: %s", path_or_url, strerror(errno));
    return NULL;
  }
  char *source = load_game_text(text, error, error_size);
  free(text);
  return source;
}

// "// @title Name" in the first lines of a game.
static char *game_title(const char *source) {
  const char *p = strstr(source, "@title");
  if (!p || p - source > 2000) return NULL;
  p += 6;
  while (*p == ' ' || *p == '\t') p++;
  const char *end = p;
  while (*end && *end != '\n' && *end != '\r') end++;
  while (end > p && (end[-1] == ' ' || end[-1] == '\t')) end--;
  if (end == p) return NULL;
  return strndup(p, (size_t)(end - p));
}

// ---------------------------------------------------------------- game list

typedef struct {
  char *path, *name;
} Game;

static Game games[MAX_GAMES];
static int game_count;

static int compare_games(const void *a, const void *b) {
  return strcasecmp(((const Game *)a)->name, ((const Game *)b)->name);
}

static void scan_games(const char *dir) {
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *entry;
  while ((entry = readdir(d)) && game_count < MAX_GAMES) {
    const char *dot = strrchr(entry->d_name, '.');
    if (entry->d_name[0] == '.' || !dot) continue;
    if (strcasecmp(dot, ".js") && strcasecmp(dot, ".txt") && strcasecmp(dot, ".url")) continue;
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/%s", dir, entry->d_name);
    char error[256];
    char *source = load_game(path, error, sizeof error);
    char *name = source ? game_title(source) : NULL;
    if (!name) name = strndup(entry->d_name, (size_t)(dot - entry->d_name));
    free(source);
    games[game_count++] = (Game){strdup(path), name};
  }
  closedir(d);
  qsort(games, (size_t)game_count, sizeof *games, compare_games);
}

// ---------------------------------------------------------------- audio

#define QUEUE_SIZE 1024
typedef struct {
  int ch; // -1 resets the chip
  Program *program;
} Command;

static AY ay;
static SDL_AudioDeviceID audio_device;
static SDL_mutex *queue_lock;
static Command queue[QUEUE_SIZE];
static int queue_head, queue_tail;
static int muted;
static Uint32 framebuffer[W * H]; // last frame, for --shot

static void enqueue(int ch, Program *program) {
  SDL_LockMutex(queue_lock);
  int next = (queue_tail + 1) % QUEUE_SIZE;
  if (next == queue_head) program_free(program); // full: drop
  else {
    queue[queue_tail] = (Command){ch, program};
    queue_tail = next;
  }
  SDL_UnlockMutex(queue_lock);
}

static void audio_callback(void *userdata, Uint8 *stream, int bytes) {
  (void)userdata;
  SDL_LockMutex(queue_lock);
  while (queue_head != queue_tail) {
    Command command = queue[queue_head];
    queue_head = (queue_head + 1) % QUEUE_SIZE;
    if (command.ch < 0) ay_reset(&ay);
    else ay_play(&ay, command.ch, command.program);
  }
  SDL_UnlockMutex(queue_lock);

  Sint16 *out = (Sint16 *)stream;
  const int samples = bytes / 2;
  for (int i = 0; i < samples; i++) {
    double value = ay_sample(&ay) * 0.9;
    if (value > 1) value = 1;
    if (value < -1) value = -1;
    out[i] = muted ? 0 : (Sint16)(value * 32767);
  }
}

static void audio_open(void) {
  queue_lock = SDL_CreateMutex();
  SDL_AudioSpec want = {0}, have;
  want.freq = 48000;
  want.format = AUDIO_S16SYS;
  want.channels = 1;
  want.samples = 1024;
  want.callback = audio_callback;
  audio_device = SDL_OpenAudioDevice(NULL, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
  if (!audio_device) {
    fprintf(stderr, "playload: no sound: %s\n", SDL_GetError());
    ay_init(&ay, 48000);
    return;
  }
  ay_init(&ay, have.freq);
  SDL_PauseAudioDevice(audio_device, 0);
}

// ---------------------------------------------------------------- JavaScript

static JSRuntime *rt;
static JSContext *ctx;
static JSValue host;
static Uint64 deadline;

static int interrupt(JSRuntime *runtime, void *opaque) {
  (void)runtime;
  (void)opaque;
  return deadline && (Uint64)SDL_GetTicks() > deadline;
}

static void arm(Uint64 ms) { deadline = (Uint64)SDL_GetTicks() + ms; }

static char *exception_text(void) {
  JSValue exception = JS_GetException(ctx);
  JSValue fn = JS_GetPropertyStr(ctx, host, "errorText");
  JSValue text = JS_Call(ctx, fn, host, 1, &exception);
  const char *s = JS_ToCString(ctx, JS_IsException(text) ? exception : text);
  char *copy = strdup(s ? s : "Game error");
  if (JS_IsException(text)) JS_FreeValue(ctx, JS_GetException(ctx));
  JS_FreeCString(ctx, s);
  JS_FreeValue(ctx, text);
  JS_FreeValue(ctx, fn);
  JS_FreeValue(ctx, exception);
  return copy;
}

// ---------------------------------------------------------------- backends
// Both backends answer the same requests (see js/host.js request()):
//   'f' frame(mask)  'l' load(source)  'm' menu(namesJSON, title)
//   'e' message(title, text)  's' seed(number)
// and leave a frame, sound commands and the menu choice in these buffers.

static uint8_t frame_pixels[W * H];
static int have_pixels;
static double *sound_data;
static size_t sound_count, sound_capacity;
static int chosen_index = -1;

static void keep_sounds(const double *data, size_t count) {
  if (count > sound_capacity) {
    sound_data = realloc(sound_data, count * sizeof *sound_data);
    sound_capacity = count;
  }
  if (count) memcpy(sound_data, data, count * sizeof *sound_data);
  sound_count = count;
}

static int quickjs_request(char kind, int number, const char *a, const char *b, char **error) {
  JSValue fn = JS_GetPropertyStr(ctx, host, "request");
  JSValue argv[4] = {JS_NewStringLen(ctx, &kind, 1), JS_NewInt32(ctx, number),
                     JS_NewString(ctx, a ? a : ""), JS_NewString(ctx, b ? b : "")};
  arm(kind == 'l' ? 10000 : 3000); // load may run long setup code
  JSValue result = JS_Call(ctx, fn, host, 4, argv);
  deadline = 0;
  JS_FreeValue(ctx, fn);
  for (int i = 0; i < 4; i++) JS_FreeValue(ctx, argv[i]);
  if (JS_IsException(result)) {
    if (error) *error = exception_text();
    else JS_FreeValue(ctx, JS_GetException(ctx));
    return -1;
  }
  int32_t value = 0;
  JS_ToInt32(ctx, &value, result);
  JS_FreeValue(ctx, result);

  JSValue out = JS_GetPropertyStr(ctx, host, "out");
  size_t length = 0;
  uint8_t *pixels = JS_GetUint8Array(ctx, &length, out);
  if (pixels && length >= W * H) {
    memcpy(frame_pixels, pixels, W * H);
    have_pixels = 1;
  } else JS_FreeValue(ctx, JS_GetException(ctx));
  JS_FreeValue(ctx, out);

  sound_count = 0;
  JSValue snd = JS_GetPropertyStr(ctx, host, "snd");
  if (!JS_IsNull(snd) && !JS_IsUndefined(snd)) {
    size_t offset, bytes, element, size;
    JSValue buffer = JS_GetTypedArrayBuffer(ctx, snd, &offset, &bytes, &element);
    uint8_t *base = JS_GetArrayBuffer(ctx, &size, buffer);
    if (base && element == 8) keep_sounds((const double *)(base + offset), bytes / 8);
    else JS_FreeValue(ctx, JS_GetException(ctx));
    JS_FreeValue(ctx, buffer);
  }
  JS_FreeValue(ctx, snd);
  JS_SetPropertyStr(ctx, host, "snd", JS_NULL);

  JSValue chosen = JS_GetPropertyStr(ctx, host, "chosen");
  int32_t index = -1;
  JS_ToInt32(ctx, &index, chosen);
  JS_FreeValue(ctx, chosen);
  chosen_index = index;
  return value;
}

// Node: a child process running node_host.mjs, spoken to over two pipes.
static const char *node_binary, *node_script;
static pid_t node_pid;
static int node_in = -1, node_out = -1; // our ends: write requests / read answers

static int node_start(void) {
  int to_child[2], from_child[2];
  if (pipe(to_child) || pipe(from_child)) return 0;
  node_pid = fork();
  if (node_pid == 0) {
    dup2(to_child[0], 0);
    dup2(from_child[1], 1);
    close(to_child[1]);
    close(from_child[0]);
    execlp(node_binary, node_binary, "--max-old-space-size=192", node_script, (char *)NULL);
    _exit(127);
  }
  close(to_child[0]);
  close(from_child[1]);
  node_in = to_child[1];
  node_out = from_child[0];
  return node_pid > 0;
}

static void node_stop(void) {
  if (node_pid > 0) {
    kill(node_pid, SIGKILL);
    waitpid(node_pid, NULL, 0);
  }
  if (node_in >= 0) close(node_in);
  if (node_out >= 0) close(node_out);
  node_pid = 0;
  node_in = node_out = -1;
}

static int write_all(int fd, const void *data, size_t length) {
  const char *p = data;
  while (length) {
    ssize_t n = write(fd, p, length);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return 0;
    p += n;
    length -= (size_t)n;
  }
  return 1;
}

// Reads exactly length bytes, giving up after timeout_ms without progress.
static int read_all(int fd, void *data, size_t length, int timeout_ms) {
  char *p = data;
  while (length) {
    struct pollfd pfd = {fd, POLLIN, 0};
    int ready = poll(&pfd, 1, timeout_ms);
    if (ready < 0 && errno == EINTR) continue;
    if (ready <= 0) return 0;
    ssize_t n = read(fd, p, length);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return 0;
    p += n;
    length -= (size_t)n;
  }
  return 1;
}

static int node_request(char kind, int number, const char *a, const char *b, char **error) {
  if (node_pid <= 0 && !node_start()) {
    if (error) *error = strdup("Cannot start node");
    return -1;
  }
  a = a ? a : "";
  b = b ? b : "";
  uint8_t head[13];
  uint32_t la = (uint32_t)strlen(a), lb = (uint32_t)strlen(b);
  head[0] = (uint8_t)kind;
  memcpy(head + 1, &number, 4);
  memcpy(head + 5, &la, 4);
  memcpy(head + 9, &lb, 4);
  // Slow handhelds: a game frame gets 10 s, loading (and Node's start) 20 s.
  const int timeout = kind == 'f' ? 10000 : 20000;
  int32_t answer[5];
  if (!write_all(node_in, head, 13) || !write_all(node_in, a, la) || !write_all(node_in, b, lb) ||
      !read_all(node_out, answer, sizeof answer, timeout)) {
    node_stop();
    if (error) *error = strdup("The game stopped responding.");
    return -1;
  }
  const int32_t result = answer[0];
  const uint32_t error_length = (uint32_t)answer[2], pixel_length = (uint32_t)answer[3],
                 sounds = (uint32_t)answer[4];
  char *message = malloc(error_length + 1);
  double *data = malloc((sounds ? sounds : 1) * sizeof(double));
  uint8_t *pixels = malloc(pixel_length ? pixel_length : 1);
  int ok = read_all(node_out, message, error_length, timeout) &&
           read_all(node_out, pixels, pixel_length, timeout) &&
           read_all(node_out, data, sounds * sizeof(double), timeout);
  message[ok ? error_length : 0] = 0;
  if (!ok) {
    node_stop();
    free(message);
    free(pixels);
    free(data);
    if (error) *error = strdup("The game engine stopped.");
    return -1;
  }
  if (pixel_length >= W * H) {
    memcpy(frame_pixels, pixels, W * H);
    have_pixels = 1;
  }
  keep_sounds(data, sounds);
  chosen_index = answer[1];
  free(pixels);
  free(data);
  if (result < 0 && error) *error = message;
  else free(message);
  return result;
}

static int use_node;
// auto mode: games start on QuickJS (instant, steady) and move to Node when too slow.
static int node_available, auto_engine;

// Whether node really starts (a bundled build may need a newer glibc than the firmware has).
// Checked once, at the first switch, so games that QuickJS runs fast enough never pay for it.
static int node_runs(void) {
  static int known = -1;
  if (known >= 0) return known;
  pid_t pid = fork();
  if (pid == 0) {
    int null = open("/dev/null", O_WRONLY);
    dup2(null, 1);
    dup2(null, 2);
    execlp(node_binary, node_binary, "--version", (char *)NULL);
    _exit(127);
  }
  int status = 0;
  known = pid > 0 && waitpid(pid, &status, 0) == pid && WIFEXITED(status) && !WEXITSTATUS(status);
  if (!known) fprintf(stderr, "playload: %s does not run, staying on quickjs\n", node_binary);
  return known;
}

// auto mode, still on QuickJS, and a working node to move to.
static int can_switch(void) { return auto_engine && node_available && !use_node && node_runs(); }
static char current_game[PATH_MAX * 2];
static int game_frames;
static double game_seconds;

static int request(char kind, int number, const char *a, const char *b, char **error) {
  return use_node ? node_request(kind, number, a, b, error)
                  : quickjs_request(kind, number, a, b, error);
}

// Copy the last frame to the texture and hand its sound commands to the sound chip.
static void collect(SDL_Texture *texture) {
  if (have_pixels) {
    Uint32 *dest;
    int pitch;
    if (SDL_LockTexture(texture, NULL, (void **)&dest, &pitch) == 0) {
      for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
          dest[y * (pitch / 4) + x] = framebuffer[y * W + x] =
              palette[frame_pixels[y * W + x] & 7];
      SDL_UnlockTexture(texture);
    }
  }
  const double *d = sound_data;
  const size_t total = sound_count;
  size_t i = 0;
  const int sounds = total ? (int)d[i++] : 0;
  for (int s = 0; s < sounds && i + 3 <= total; s++) {
    const int ch = (int)d[i], events = (int)d[i + 1], fixed = (int)d[i + 2];
    i += 3;
    if (ch < 0 || ch > 2 || events < 0 || i + (size_t)events * 3 > total) break;
    Program *program = malloc(sizeof *program);
    program->length = events;
    program->fixed_volume = fixed;
    program->code = malloc(sizeof(Event) * (events ? events : 1));
    for (int e = 0; e < events; e++, i += 3)
      program->code[e] = (Event){(int)d[i], d[i + 1], d[i + 2]};
    enqueue(ch, program);
  }
  sound_count = 0;
}

// console.log and friends write to stderr.
static JSValue js_print(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  for (int i = 0; i < argc; i++) {
    const char *s = JS_ToCString(c, argv[i]);
    fprintf(stderr, "%s%s", i ? " " : "", s ? s : "?");
    JS_FreeCString(c, s);
  }
  fputc('\n', stderr);
  return JS_UNDEFINED;
}

// __pl_draw(pixels, pattern, x, y, col1, col2): the engine's draw() pixel loop.
// col2 < 0 leaves paper pixels transparent (sprites).
static JSValue js_draw(JSContext *c, JSValueConst this_val, int argc, JSValueConst *argv) {
  (void)this_val;
  if (argc < 6) return JS_UNDEFINED;
  size_t pixels_size, pattern_size;
  uint8_t *pixels = JS_GetUint8Array(c, &pixels_size, argv[0]);
  uint8_t *pattern = JS_GetUint8Array(c, &pattern_size, argv[1]);
  if (!pixels || !pattern) return JS_EXCEPTION;
  int32_t x, y, col1, col2;
  JS_ToInt32(c, &x, argv[2]);
  JS_ToInt32(c, &y, argv[3]);
  JS_ToInt32(c, &col1, argv[4]);
  JS_ToInt32(c, &col2, argv[5]);
  if (pixels_size < W * H || pattern_size < 8) return JS_UNDEFINED;
  for (int row = 0; row < 8; row++) {
    const int py = y + row;
    if (py < 0 || py >= H) continue;
    uint8_t *line = pixels + py * W;
    const int bits = pattern[row];
    for (int bit = 0; bit < 8; bit++) {
      const int px = x + bit;
      if (px < 0 || px >= W) continue;
      if (bits & (128 >> bit)) line[px] = (uint8_t)col1;
      else if (col2 >= 0) line[px] = (uint8_t)col2;
    }
  }
  return JS_UNDEFINED;
}

static int js_open(void) {
  rt = JS_NewRuntime();
  JS_SetMemoryLimit(rt, 256 * 1024 * 1024);
  JS_SetMaxStackSize(rt, 4 * 1024 * 1024);
  JS_SetInterruptHandler(rt, interrupt, NULL);
  ctx = JS_NewContext(rt);
  JSValue g = JS_GetGlobalObject(ctx);
  JS_SetPropertyStr(ctx, g, "__print", JS_NewCFunction(ctx, js_print, "__print", 1));
  JS_SetPropertyStr(ctx, g, "__pl_draw", JS_NewCFunction(ctx, js_draw, "__pl_draw", 6));
  JS_FreeValue(ctx, g);
  JSValue result = JS_Eval(ctx, (const char *)host_bundle_js, host_bundle_js_len, "host.js",
                           JS_EVAL_TYPE_GLOBAL);
  if (JS_IsException(result)) {
    JSValue exception = JS_GetException(ctx);
    const char *s = JS_ToCString(ctx, exception);
    fprintf(stderr, "playload: host script failed: %s\n", s);
    return 0;
  }
  JS_FreeValue(ctx, result);
  JSValue global = JS_GetGlobalObject(ctx);
  host = JS_GetPropertyStr(ctx, global, "playload");
  JS_FreeValue(ctx, global);
  return 1;
}

// ---------------------------------------------------------------- input

enum { B_UP = 1, B_DOWN = 2, B_LEFT = 4, B_RIGHT = 8, B_A = 16, B_B = 32, B_SELECT = 64,
       B_START = 128, B_QUIT = 256 };

// Raw joystick fallback (pads SDL has no mapping for): button numbers for
// up, down, left, right, A, B, select, start. Override with PLAYLOAD_JOY.
static int joy_map[8] = {-1, -1, -1, -1, 0, 1, -1, -1};
static int swap_ab;
static int input_test;

static void parse_joy_map(void) {
  const char *env = getenv("PLAYLOAD_JOY");
  if (!env) return;
  sscanf(env, "%d,%d,%d,%d,%d,%d,%d,%d", &joy_map[0], &joy_map[1], &joy_map[2], &joy_map[3],
         &joy_map[4], &joy_map[5], &joy_map[6], &joy_map[7]);
}

static void open_pads(void) {
  for (int i = 0; i < SDL_NumJoysticks(); i++) {
    if (SDL_IsGameController(i)) {
      SDL_GameController *pad = SDL_GameControllerOpen(i);
      fprintf(stderr, "playload: controller %d: %s\n", i, SDL_GameControllerName(pad));
    } else {
      SDL_Joystick *joy = SDL_JoystickOpen(i);
      char guid[64];
      SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(joy), guid, sizeof guid);
      fprintf(stderr, "playload: joystick %d (no mapping, guid %s): %s, %d buttons, %d hats\n",
              i, guid, SDL_JoystickName(joy), SDL_JoystickNumButtons(joy),
              SDL_JoystickNumHats(joy));
    }
  }
}

static int read_input(void) {
  int mask = 0;
  const Uint8 *keys = SDL_GetKeyboardState(NULL);
  if (keys[SDL_SCANCODE_UP] || keys[SDL_SCANCODE_W]) mask |= B_UP;
  if (keys[SDL_SCANCODE_DOWN] || keys[SDL_SCANCODE_S]) mask |= B_DOWN;
  if (keys[SDL_SCANCODE_LEFT] || keys[SDL_SCANCODE_A]) mask |= B_LEFT;
  if (keys[SDL_SCANCODE_RIGHT] || keys[SDL_SCANCODE_D]) mask |= B_RIGHT;
  if (keys[SDL_SCANCODE_Z] || keys[SDL_SCANCODE_J] || keys[SDL_SCANCODE_RETURN]) mask |= B_A;
  if (keys[SDL_SCANCODE_X] || keys[SDL_SCANCODE_K] || keys[SDL_SCANCODE_BACKSPACE]) mask |= B_B;
  if (keys[SDL_SCANCODE_ESCAPE]) mask |= B_QUIT;

  for (int i = 0; i < SDL_NumJoysticks(); i++) {
    SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(i);
    SDL_GameController *pad = SDL_GameControllerFromInstanceID(id);
    if (pad) {
      // Like the browser: bottom face button is Ⓐ, right face button is Ⓑ.
      if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_UP)) mask |= B_UP;
      if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) mask |= B_DOWN;
      if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) mask |= B_LEFT;
      if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) mask |= B_RIGHT;
      if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_A)) mask |= swap_ab ? B_B : B_A;
      if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_B)) mask |= swap_ab ? B_A : B_B;
      if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK)) mask |= B_SELECT;
      if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START)) mask |= B_START;
      if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_GUIDE)) mask |= B_QUIT;
      const int x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX),
                y = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
      if (y < -16000) mask |= B_UP;
      if (y > 16000) mask |= B_DOWN;
      if (x < -16000) mask |= B_LEFT;
      if (x > 16000) mask |= B_RIGHT;
      continue;
    }
    SDL_Joystick *joy = SDL_JoystickFromInstanceID(id);
    if (!joy) continue;
    for (int b = 0; b < 8; b++)
      if (joy_map[b] >= 0 && SDL_JoystickGetButton(joy, joy_map[b])) mask |= 1 << b;
    for (int h = 0; h < SDL_JoystickNumHats(joy); h++) {
      const Uint8 hat = SDL_JoystickGetHat(joy, h);
      if (hat & SDL_HAT_UP) mask |= B_UP;
      if (hat & SDL_HAT_DOWN) mask |= B_DOWN;
      if (hat & SDL_HAT_LEFT) mask |= B_LEFT;
      if (hat & SDL_HAT_RIGHT) mask |= B_RIGHT;
    }
    if (SDL_JoystickNumAxes(joy) >= 2) {
      const int x = SDL_JoystickGetAxis(joy, 0), y = SDL_JoystickGetAxis(joy, 1);
      if (y < -16000) mask |= B_UP;
      if (y > 16000) mask |= B_DOWN;
      if (x < -16000) mask |= B_LEFT;
      if (x > 16000) mask |= B_RIGHT;
    }
  }
  return mask;
}

// ---------------------------------------------------------------- main loop

enum { MENU, GAME, MESSAGE };

static int state;
static int direct; // started with a game on the command line: no menu

static void show_message(const char *title, const char *text) {
  request('e', 0, title, text, NULL);
  state = MESSAGE;
}

// Game names as a JSON array of strings.
static char *names_json(void) {
  size_t capacity = 64, length = 0;
  char *out = malloc(capacity);
  out[length++] = '[';
  for (int i = 0; i < game_count; i++) {
    const char *name = games[i].name;
    if (capacity < length + strlen(name) * 6 + 8) out = realloc(out, capacity = (length + strlen(name) * 6 + 8) * 2);
    if (i) out[length++] = ',';
    out[length++] = '"';
    for (const unsigned char *c = (const unsigned char *)name; *c; c++) {
      if (*c == '"' || *c == '\\') length += (size_t)sprintf(out + length, "\\%c", *c);
      else if (*c < 0x20) length += (size_t)sprintf(out + length, "\\u%04x", *c);
      else out[length++] = (char)*c;
    }
    out[length++] = '"';
  }
  out[length++] = ']';
  out[length] = 0;
  return out;
}

static void show_menu(void) {
  char *names = names_json();
  request('m', 0, names, "PLAYLOAD", NULL);
  free(names);
  state = MENU;
}

static int start_game(const char *path_or_url) {
  if (path_or_url != current_game) snprintf(current_game, sizeof current_game, "%s", path_or_url);
  game_frames = 0;
  game_seconds = 0;
  enqueue(-1, NULL);
  char error[512];
  char *source = load_game(path_or_url, error, sizeof error);
  if (!source) {
    show_message("CANNOT LOAD", error);
    return 0;
  }
  char *failure = NULL;
  int delay = request('l', 0, source, NULL, &failure);
  if (delay < 0 && can_switch()) {
    // QuickJS gave up (too slow, or a missing feature): try again on Node.
    fprintf(stderr, "playload: quickjs: %s; retrying on node\n", failure);
    free(failure);
    failure = NULL;
    use_node = 1;
    delay = request('l', 0, source, NULL, &failure);
  }
  free(source);
  if (delay < 0) {
    fprintf(stderr, "playload: %s\n", failure);
    show_message("GAME ERROR", failure);
    free(failure);
    return -1;
  }
  state = GAME;
  return delay;
}

static int in_path(const char *program) {
  if (strchr(program, '/')) return access(program, X_OK) == 0;
  const char *path = getenv("PATH");
  if (!path) return 0;
  char *copy = strdup(path), *save = NULL;
  int found = 0;
  for (char *dir = strtok_r(copy, ":", &save); dir && !found; dir = strtok_r(NULL, ":", &save)) {
    char full[PATH_MAX];
    snprintf(full, sizeof full, "%s/%s", dir, program);
    found = access(full, X_OK) == 0;
  }
  free(copy);
  return found;
}

// quickjs: built in, starts instantly. node: JIT, much faster for heavy games.
// auto: node when it and node_host.mjs (next to this program) are present.
// Node: $PLAYLOAD_NODE, else a node next to this program (the RGB30 port ships one), else PATH.
static void choose_engine(const char *engine) {
  static char script[PATH_MAX], bundled[PATH_MAX];
  char *base = SDL_GetBasePath();
  snprintf(script, sizeof script, "%snode_host.mjs", base ? base : "./");
  snprintf(bundled, sizeof bundled, "%snode", base ? base : "./");
  SDL_free(base);
  node_script = script;
  node_binary = getenv("PLAYLOAD_NODE");
  if (!node_binary) node_binary = access(bundled, X_OK) == 0 ? bundled : "node";
  const int available = access(node_script, R_OK) == 0 && in_path(node_binary);
  auto_engine = !strcmp(engine, "auto");
  node_available = available;
  use_node = !strcmp(engine, "node");
  if (use_node && !node_start()) use_node = 0;
  fprintf(stderr, "playload: engine %s\n",
          use_node ? "node" : auto_engine && available ? "auto (quickjs, node when slow)" : "quickjs");
  if (available) fprintf(stderr, "playload: node: %s\n", node_binary);
}

static void usage(void) {
  puts("usage: playload [options] [game.js | link.txt | 'https://kitao.dev/playload/app/#v1...']\n"
       "  --games DIR     folder with games for the menu (default: games/ next to the program)\n"
       "  --fullscreen    start in fullscreen (F11 toggles)\n"
       "  --swap-ab       swap Ⓐ and Ⓑ on game controllers\n"
       "  --mute          no sound\n"
       "  --engine E      quickjs, node or auto (default; node if installed)\n"
       "  --input-test    print controller events\n"
       "  --frames N --shot FILE.bmp   run N frames, save the last one (for tests)\n"
       "keys: arrows/WASD, Z/J = Ⓐ, X/K = Ⓑ, Esc = back/quit, F11 = fullscreen\n"
       "pad:  d-pad/stick, A/B, Select+Start = back/quit");
}

int main(int argc, char **argv) {
  const char *games_dir = NULL, *game_arg = NULL, *engine = NULL;
  int fullscreen = 0, frame_limit = 0, frames = 0, bench = 0;
  FILE *dump = NULL;
  double js_seconds = 0, worst = 0;
  const char *shot = NULL;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--games") && i + 1 < argc) games_dir = argv[++i];
    else if (!strcmp(argv[i], "--fullscreen")) fullscreen = 1;
    else if (!strcmp(argv[i], "--swap-ab")) swap_ab = 1;
    else if (!strcmp(argv[i], "--mute")) muted = 1;
    else if (!strcmp(argv[i], "--engine") && i + 1 < argc) engine = argv[++i];
    else if (!strcmp(argv[i], "--input-test")) input_test = 1;
    else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frame_limit = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--bench") && i + 1 < argc) frame_limit = atoi(argv[++i]), bench = 1;
    else if (!strcmp(argv[i], "--dump") && i + 1 < argc) dump = fopen(argv[++i], "wb");
    else if (!strcmp(argv[i], "--shot") && i + 1 < argc) shot = argv[++i];
    else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
      usage();
      return 0;
    } else game_arg = argv[i];
  }
  if (getenv("PLAYLOAD_SWAP_AB")) swap_ab = 1;
  if (!engine) engine = getenv("PLAYLOAD_ENGINE");
  if (!engine) engine = "auto";
  parse_joy_map();

  char default_dir[PATH_MAX];
  if (!games_dir) {
    char *base = SDL_GetBasePath();
    snprintf(default_dir, sizeof default_dir, "%sgames", base ? base : "./");
    SDL_free(base);
    games_dir = default_dir;
  }

  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK) !=
      0) {
    fprintf(stderr, "playload: SDL_Init: %s\n", SDL_GetError());
    return 1;
  }
  char *base = SDL_GetBasePath();
  if (base) {
    char db[PATH_MAX];
    snprintf(db, sizeof db, "%sgamecontrollerdb.txt", base);
    if (access(db, R_OK) == 0) SDL_GameControllerAddMappingsFromFile(db);
    SDL_free(base);
  }
  const char *db_env = getenv("SDL_GAMECONTROLLERCONFIG_FILE");
  if (db_env) SDL_GameControllerAddMappingsFromFile(db_env);

  const char *driver = SDL_GetCurrentVideoDriver();
  if (driver && (!strcmp(driver, "KMSDRM") || !strcmp(driver, "kmsdrm"))) fullscreen = 1;
  SDL_Window *window =
      SDL_CreateWindow("Playload", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, W * 4, H * 4,
                       SDL_WINDOW_RESIZABLE | (fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
  if (!window) {
    fprintf(stderr, "playload: window: %s\n", SDL_GetError());
    return 1;
  }
  SDL_Renderer *renderer =
      SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  if (!renderer) renderer = SDL_CreateRenderer(window, -1, 0);
  SDL_Texture *texture =
      SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, W, H);
  if (fullscreen) SDL_ShowCursor(SDL_DISABLE);

  open_pads();
  audio_open();
  if (!js_open()) return 1;
  signal(SIGPIPE, SIG_IGN);
  choose_engine(engine);

  if (dump) { // tests: seeded random before the game loads
    request('s', 12345, NULL, NULL, NULL);
  }
  int delay = 0;
  if (game_arg) {
    direct = 1;
    delay = start_game(game_arg);
    if (delay < 0) delay = 0;
  } else {
    scan_games(games_dir);
    fprintf(stderr, "playload: %d games in %s\n", game_count, games_dir);
    show_menu();
  }
  collect(texture);

  const Uint64 frequency = SDL_GetPerformanceFrequency();
  const double frame_time = 1.0 / 60;
  double accumulator = 0;
  Uint64 last = SDL_GetPerformanceCounter();
  int previous = 0, running = 1;

  while (running) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      if (event.type == SDL_QUIT) running = 0;
      else if (event.type == SDL_KEYDOWN && event.key.keysym.scancode == SDL_SCANCODE_F11) {
        fullscreen = !fullscreen;
        SDL_SetWindowFullscreen(window, fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
      } else if (event.type == SDL_CONTROLLERDEVICEADDED) {
        if (!SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(event.cdevice.which)))
          SDL_GameControllerOpen(event.cdevice.which);
      } else if (input_test) {
        if (event.type == SDL_JOYBUTTONDOWN)
          printf("joystick %d button %d\n", event.jbutton.which, event.jbutton.button);
        else if (event.type == SDL_JOYHATMOTION)
          printf("joystick %d hat %d = %d\n", event.jhat.which, event.jhat.hat, event.jhat.value);
        else if (event.type == SDL_JOYAXISMOTION && abs(event.jaxis.value) > 16000)
          printf("joystick %d axis %d = %d\n", event.jaxis.which, event.jaxis.axis,
                 event.jaxis.value);
        else if (event.type == SDL_CONTROLLERBUTTONDOWN)
          printf("controller %d button %s\n", event.cbutton.which,
                 SDL_GameControllerGetStringForButton(event.cbutton.button));
        fflush(stdout);
      }
    }

    // Tests: scripted input, the same sequence as tests/reference.mjs.
    const int mask = dump ? ((frames * 7 / 13) % 5 == 0 ? 16 : 0) | (1 << ((frames / 23) % 4)) |
                                ((frames / 31) % 3 == 0 ? 32 : 0)
                          : read_input();
    const int pressed = mask & ~previous;
    previous = mask;
    const int back = (pressed & B_QUIT) ||
                     ((mask & (B_SELECT | B_START)) == (B_SELECT | B_START) &&
                      (pressed & (B_SELECT | B_START)));

    if (back) {
      if (state == MENU || direct) running = 0;
      else {
        enqueue(-1, NULL);
        show_menu();
        collect(texture);
      }
    } else if (state == MESSAGE && (pressed & (B_B | B_START | B_A))) {
      if (direct) running = 0;
      else {
        show_menu();
        collect(texture);
      }
    }

    const Uint64 now = SDL_GetPerformanceCounter();
    accumulator += (double)(now - last) / frequency;
    last = now;
    if (accumulator > 0.25) accumulator = frame_time; // long stall: drop it
    if (bench) accumulator = frame_time;

    while (running && accumulator >= frame_time) {
      accumulator -= frame_time;
      if (delay > 0) { // engine asked for processing delay (sprite/PCG overflow)
        delay--;
        continue;
      }
      if (state == MESSAGE) break;
      char *failure = NULL;
      const Uint64 t0 = SDL_GetPerformanceCounter();
      const int result = request('f', mask & 63, NULL, NULL, &failure);
      const double spent = (double)(SDL_GetPerformanceCounter() - t0) / frequency;
      js_seconds += spent;
      if (state == GAME) {
        game_seconds += spent;
        // Too slow for 60 fps on QuickJS: restart this game on Node (JIT).
        ++game_frames;
        const int decide = game_frames == 30 || (game_frames >= 5 && game_frames < 30 &&
                                                 game_seconds > 1.0);
        if (decide && game_seconds / game_frames > 0.014 && can_switch()) {
          fprintf(stderr, "playload: %.1f ms per frame, switching to node\n",
                  game_seconds / game_frames * 1000);
          use_node = 1;
          delay = start_game(current_game);
          if (delay < 0) delay = 0;
          collect(texture);
          continue;
        }
      }
      if (spent > worst) worst = spent;
      if (result < 0 && state == GAME && can_switch()) {
        fprintf(stderr, "playload: quickjs: %s; restarting on node\n", failure);
        free(failure);
        use_node = 1;
        delay = start_game(current_game);
        if (delay < 0) delay = 0;
        collect(texture);
        continue;
      }
      if (result < 0) {
        fprintf(stderr, "playload: %s\n", failure);
        enqueue(-1, NULL);
        show_message("GAME ERROR", failure);
        free(failure);
      } else delay = result;
      collect(texture);
      if (dump) { // FNV-1a of the frame's palette indices, one line per frame
        uint32_t hash = 2166136261u;
        for (int p = 0; p < W * H; p++) {
          int index = 0;
          while (index < 7 && palette[index] != framebuffer[p]) index++;
          hash = (hash ^ (uint32_t)index) * 16777619u;
        }
        fprintf(dump, "%d %08x %d\n", frames, hash, result);
      }
      if (frame_limit && ++frames >= frame_limit) running = 0;

      if (state == MENU) {
        const int index = chosen_index;
        if (index >= 0 && index < game_count) {
          if (auto_engine) use_node = 0;
          delay = start_game(games[index].path);
          if (delay < 0) delay = 0;
          collect(texture);
          previous = mask; // the A press that chose the game is not a game press
        }
      }
    }


    int ow, oh;
    SDL_GetRendererOutputSize(renderer, &ow, &oh);
    int scale = ow / W < oh / H ? ow / W : oh / H;
    if (scale < 1) scale = 1;
    SDL_Rect dest = {(ow - W * scale) / 2, (oh - H * scale) / 2, W * scale, H * scale};
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    SDL_RenderCopy(renderer, texture, NULL, &dest);
    SDL_RenderPresent(renderer);
  }

  if (frame_limit)
    printf("frames %d  avg %.2f ms  worst %.2f ms\n", frames, frames ? js_seconds * 1000 / frames : 0,
           worst * 1000);
  if (dump) fclose(dump);
  if (shot) {
    SDL_Surface *surface =
        SDL_CreateRGBSurfaceWithFormatFrom(framebuffer, W, H, 32, W * 4, SDL_PIXELFORMAT_RGB888);
    SDL_SaveBMP(surface, shot);
    SDL_FreeSurface(surface);
  }
  node_stop();
  if (audio_device) SDL_CloseAudioDevice(audio_device);
  SDL_Quit();
  return 0;
}
