// C port of the AY class in playload/src/engine/sound.js. Keep the two in step.
#include "ay.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define LOOP_UNSET INT_MIN
#define KERNEL_LENGTH 257

void program_free(Program *program) {
  if (!program) return;
  free(program->code);
  free(program);
}

static void voice_free(Voice *voice) {
  if (!voice) return;
  program_free(voice->program);
  free(voice->loops);
  free(voice);
}

static void clear_voice(AY *ay, int ch) {
  voice_free(ay->voices[ch]);
  ay->voices[ch] = NULL;
}

static void trigger(AY *ay) {
  ay->envelope_phase = 0;
  ay->envelope_step = 0;
  ay->attack = !!(ay->shape & 4);
  ay->envelope_held = 0;
  ay->envelope_level = ay->attack ? 0 : 15;
}

void ay_init(AY *ay, double sample_rate) {
  memset(ay, 0, sizeof *ay);
  ay->sample_rate = sample_rate;
  ay->clock = 1773400;
  ay->oversample = 8;
  ay->dc_decay = exp((-2 * M_PI * 20) / sample_rate);

  // Matthew Westcott's public-domain AY measurements (2001), with DC removed.
  static const double volts[16] = {1.147, 1.162, 1.169, 1.178, 1.192, 1.213, 1.238, 1.299,
                                   1.336, 1.457, 1.573, 1.707, 1.882, 2.06,  2.32,  2.58};
  for (int i = 0; i < 16; i++) ay->levels[i] = (volts[i] - volts[0]) / (volts[15] - volts[0]);

  const double cutoff = 0.4 / ay->oversample, middle = (KERNEL_LENGTH - 1) / 2.0;
  double sum = 0;
  for (int i = 0; i < KERNEL_LENGTH; i++) {
    const double t = i - middle, angle = (2 * M_PI * i) / (KERNEL_LENGTH - 1);
    const double window = 0.42 - 0.5 * cos(angle) + 0.08 * cos(2 * angle);
    ay->kernel[i] = (t == 0 ? 2 * cutoff : sin(2 * M_PI * cutoff * t) / (M_PI * t)) * window;
    sum += ay->kernel[i];
  }
  for (int i = 0; i < KERNEL_LENGTH; i++) ay->kernel[i] /= sum;
  ay_reset(ay);
}

void ay_reset(AY *ay) {
  for (int ch = 0; ch < 3; ch++) {
    clear_voice(ay, ch);
    ay->phase[ch] = 0;
    ay->tone_counter[ch] = 0;
    ay->tone_high[ch] = 1;
    ay->period[ch] = 1;
  }
  ay->mixer = 7;
  ay->tempo = 120;
  ay->noise = 0x1ffff;
  ay->noise_phase = 0;
  ay->noise_period = 1;
  ay->envelope_period = 65535;
  ay->shape = 0;
  trigger(ay);
  ay->last_input = ay->last_output = 0;
  memset(ay->history, 0, sizeof ay->history);
  ay->position = 0;
}

void ay_play(AY *ay, int ch, Program *program) {
  clear_voice(ay, ch);
  if (!program || program->length == 0) {
    program_free(program);
    return;
  }
  Voice *voice = calloc(1, sizeof *voice);
  voice->program = program;
  voice->loops = malloc(sizeof(int) * program->length);
  for (int i = 0; i < program->length; i++) voice->loops[i] = LOOP_UNSET;
  voice->volume = 15;
  ay->voices[ch] = voice;
}

static void set_period(AY *ay, int ch, int period) {
  // The hardware keeps its half-cycle counter and output bit across a write.
  ay->period[ch] = period;
  ay->phase[ch] = ay->tone_counter[ch] + (ay->tone_high[ch] ? 0 : 8 * period);
}

static void next(AY *ay, int ch, Voice *voice) {
  int budget = 32768;
  const Program *program = voice->program;
  while (voice->pc < program->length) {
    if (--budget == 0) {
      ay->failed = 1; // 'Score loop did not advance'
      return;
    }
    const Event *event = &program->code[voice->pc++];
    switch (event->op) {
    case OP_REPEAT: {
      const int position = voice->pc - 1, total = (int)event->b;
      const int count = voice->loops[position] != LOOP_UNSET ? voice->loops[position] : total - 1;
      if (total == 0 || count > 0) {
        voice->loops[position] = count - 1;
        voice->pc = (int)event->a;
      } else voice->loops[position] = LOOP_UNSET;
      break;
    }
    case OP_T:
      if (ch == 0) ay->tempo = event->a;
      break;
    case OP_M:
      ay->mixer = (int)event->a;
      break;
    case OP_V:
      voice->volume = (int)event->a;
      voice->envelope = 0;
      break;
    case OP_W: {
      static const int shapes[8] = {0, 4, 9, 13, 8, 12, 14, 10};
      ay->shape = shapes[(int)event->a & 7];
      break;
    }
    case OP_X:
      ay->envelope_period = fmax(0.5, event->a);
      break;
    case OP_U:
      voice->envelope = !program->fixed_volume;
      break;
    case OP_H:
      for (int i = 0; i < 3; i++) clear_voice(ay, i);
      return;
    case OP_NOTE: {
      const double frequency = event->a;
      voice->remaining += event->b;
      voice->sounding = frequency > 0;
      if (voice->sounding) {
        long period = lround(ay->clock / (16 * frequency));
        if (period < 1) period = 1;
        if (period > 4095) period = 4095;
        set_period(ay, ch, (int)period);
        if (ay->mixer & (8 << ch)) {
          const int noise = ay->period[ch] & 31;
          ay->noise_period = noise < 1 ? 1 : noise;
        }
        if (voice->envelope) trigger(ay);
      }
      return;
    }
    }
  }
  clear_voice(ay, ch);
}

// PolyBLEP smooths square-wave edges to reduce harmonics folding below Nyquist.
static double edge(double phase, double step) {
  if (phase < step) {
    const double t = phase / step;
    return 2 * t - t * t - 1;
  }
  if (phase > 1 - step) {
    const double t = (phase - 1) / step;
    return t * t + 2 * t + 1;
  }
  return 0;
}

static double tone(AY *ay, int ch) {
  const double step = ay->clock / (16.0 * ay->period[ch] * ay->sample_rate * ay->oversample),
               phase = ay->phase[ch] / (16.0 * ay->period[ch]);
  if (step * ay->oversample >= 0.5) return 0.5;
  return (phase < 0.5 ? 1 : 0) + 0.5 * (edge(phase, step) - edge(fmod(phase + 0.5, 1), step));
}

static double synth(AY *ay) {
  const double rate = ay->sample_rate * ay->oversample, clocks = ay->clock / rate;
  for (int ch = 0; ch < 3; ch++) {
    const double half = 8.0 * ay->period[ch], elapsed = ay->tone_counter[ch] + clocks;
    const double edges = floor(elapsed / half);
    ay->tone_counter[ch] = fmod(elapsed, half);
    if (fmod(edges, 2) != 0) ay->tone_high[ch] = !ay->tone_high[ch];
    ay->phase[ch] = ay->tone_counter[ch] + (ay->tone_high[ch] ? 0 : half);
  }

  ay->noise_phase += clocks;
  while (ay->noise_phase >= 16.0 * ay->noise_period) {
    ay->noise_phase -= 16.0 * ay->noise_period;
    ay->noise = (ay->noise >> 1) | (((ay->noise ^ (ay->noise >> 3)) & 1) << 16);
  }

  ay->envelope_phase += clocks;
  while (ay->envelope_phase >= 16 * ay->envelope_period) {
    ay->envelope_phase -= 16 * ay->envelope_period;
    if (ay->envelope_held) continue;
    ay->envelope_step++;
    if (ay->envelope_step == 16) {
      if (!(ay->shape & 8)) {
        ay->envelope_held = 1;
        ay->envelope_level = 0;
        continue;
      }
      if (ay->shape & 1) {
        ay->envelope_held = 1;
        ay->envelope_level = ay->shape & 2 ? (ay->attack ? 0 : 15) : ay->attack ? 15 : 0;
        continue;
      }
      if (ay->shape & 2) ay->attack = !ay->attack;
      ay->envelope_step = 0;
    }
    ay->envelope_level = ay->attack ? ay->envelope_step : 15 - ay->envelope_step;
  }

  double sum = 0;
  for (int ch = 0; ch < 3; ch++) {
    const Voice *voice = ay->voices[ch];
    if (!voice || !voice->sounding) continue;
    const double t = ay->mixer & (1 << ch) ? tone(ay, ch) : 1;
    const int noise = !(ay->mixer & (8 << ch)) || (ay->noise & 1);
    if (noise) sum += t * ay->levels[voice->envelope ? ay->envelope_level : voice->volume & 15];
  }
  // Fixed DAC gain leaves headroom for three voices; author loudness with V.
  return sum * 0.2;
}

double ay_sample(AY *ay) {
  for (int ch = 0; ch < 3; ch++) {
    Voice *voice = ay->voices[ch];
    if (voice && voice->remaining <= 0) next(ay, ch, voice);
    if (ay->failed) {
      ay->failed = 0;
      ay_reset(ay);
      return 0;
    }
    if (ay->voices[ch]) ay->voices[ch]->remaining -= ay->tempo / (60 * ay->sample_rate);
  }

  const int length = KERNEL_LENGTH, half = (KERNEL_LENGTH - 1) / 2;
  for (int i = 0; i < ay->oversample; i++) {
    const double value = synth(ay);
    ay->history[ay->position] = ay->history[ay->position + length] = value;
    ay->position = (ay->position + 1) % length;
  }

  // Duplicated history avoids wrapping in this hot loop. The kernel is symmetric.
  const double *h = ay->history + ay->position;
  double input = ay->kernel[half] * h[half];
  for (int i = 0; i < half; i++) input += ay->kernel[i] * (h[i] + h[length - 1 - i]);

  const double output = input - ay->last_input + ay->dc_decay * ay->last_output;
  ay->last_input = input;
  ay->last_output = output;
  return output;
}
