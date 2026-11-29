// Compares the C AY port with samples from the JS original: ay_test DIR COUNT
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "../src/ay.h"

static double *load(const char *path, long *count) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  fseek(f, 0, SEEK_END);
  long bytes = ftell(f);
  rewind(f);
  double *d = malloc(bytes);
  fread(d, 1, bytes, f);
  fclose(f);
  *count = bytes / 8;
  return d;
}

int main(int argc, char **argv) {
  int failures = 0;
  for (int n = 0; n < atoi(argv[2]); n++) {
    char path[512];
    long sn, en;
    snprintf(path, sizeof path, "%s/%d.score", argv[1], n);
    double *s = load(path, &sn);
    snprintf(path, sizeof path, "%s/%d.f64", argv[1], n);
    float *expected = (float *)load(path, &en);
    en *= 2; // float32 samples
    AY ay;
    ay_init(&ay, 48000);
    for (long i = 0; i < sn;) {
      int ch = (int)s[i], events = (int)s[i + 1];
      Program *p = malloc(sizeof *p);
      p->length = events;
      p->fixed_volume = (int)s[i + 2];
      p->code = malloc(sizeof(Event) * (events ? events : 1));
      i += 3;
      for (int e = 0; e < events; e++, i += 3) p->code[e] = (Event){(int)s[i], s[i + 1], s[i + 2]};
      ay_play(&ay, ch, p);
    }
    double worst = 0, energy = 0;
    for (long i = 0; i < en; i++) {
      const double v = ay_sample(&ay), d = fabs(v - expected[i]);
      if (d > worst) worst = d;
      energy += expected[i] * expected[i];
    }
    const int ok = worst < 1e-5;
    failures += !ok;
    printf("%s score %d: max error %.2e (rms %.3f)\n", ok ? "OK  " : "FAIL", n, worst,
           sqrt(energy / en));
  }
  return failures != 0;
}
