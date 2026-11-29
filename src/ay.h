// C port of the AY class in playload/src/engine/sound.js.
#pragma once

enum { OP_NOTE = 1, OP_REPEAT, OP_T, OP_M, OP_V, OP_W, OP_X, OP_U, OP_H };

typedef struct {
  int op;
  double a, b;
} Event;

typedef struct {
  int length, fixed_volume;
  Event *code;
} Program;

typedef struct {
  Program *program;
  int pc;
  int *loops; // per event index; LOOP_UNSET when absent
  double remaining;
  int volume, envelope, sounding;
} Voice;

typedef struct {
  double sample_rate, clock;
  int oversample;
  double dc_decay;
  double levels[16];
  double kernel[257];
  double history[514];

  Voice *voices[3];
  double phase[3], tone_counter[3];
  int tone_high[3], period[3];
  int mixer;
  double tempo;

  unsigned noise;
  double noise_phase;
  int noise_period;

  double envelope_period, envelope_phase;
  int shape, envelope_step, attack, envelope_held, envelope_level;

  double last_input, last_output;
  int position;
  int failed; // set when a score loop did not advance
} AY;

void ay_init(AY *ay, double sample_rate);
void ay_reset(AY *ay);
// Takes ownership of program (may be NULL or empty to silence the channel).
void ay_play(AY *ay, int ch, Program *program);
double ay_sample(AY *ay);
void program_free(Program *program);
