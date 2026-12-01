/* Mia Musica per PS Vita: lettore per ux0:music (MP3, FLAC, WAV, OGG) */
#include <vitasdk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>

#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_SIMD
#include "dr_mp3.h"
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_SIMD
#define DR_FLAC_NO_CRC
#include "dr_flac.h"
#define DR_WAV_IMPLEMENTATION
#include "dr_wav.h"
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"

unsigned int _newlib_heap_size_user = 96 * 1024 * 1024;

#define SW 960
#define SH 544
#define GRAIN 2048
#define OUT_RATE 48000
#define MAX_TRACKS 3000
#define CH_FR 1024
#define ROWS 8
#define ROW_H 50

#define C_BG 0x14161c
#define C_SF 0x1d2029
#define C_SF2 0x272b37
#define C_TX 0xe8e9f0
#define C_MU 0x8e93a6
#define C_AC 0x9aa8ff
#define C_LN 0x2c3040

/* ---------------- Elenco brani ---------------- */
typedef struct { char path[256]; char name[100]; } Track;
static Track tracks[MAX_TRACKS];
static int ntracks = 0;

static int is_audio(const char *n) {
  const char *x = strrchr(n, '.');
  if (!x) return 0;
  return !strcasecmp(x, ".mp3") || !strcasecmp(x, ".flac") || !strcasecmp(x, ".wav") || !strcasecmp(x, ".ogg");
}

static void add_track(const char *path, const char *file) {
  Track *t = &tracks[ntracks++];
  snprintf(t->path, sizeof t->path, "%s", path);
  snprintf(t->name, sizeof t->name, "%s", file);
  char *x = strrchr(t->name, '.');
  if (x) *x = 0;
  for (char *p = t->name; *p; p++) if (*p == '_') *p = ' ';
}

static void scan(const char *dir, int depth) {
  DIR *d = opendir(dir);
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d)) && ntracks < MAX_TRACKS) {
    if (e->d_name[0] == '.') continue;
    char p[256];
    snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
    struct stat st;
    if (stat(p, &st) != 0) continue;
    if (S_ISDIR(st.st_mode)) { if (depth < 5) scan(p, depth + 1); }
    else if (is_audio(e->d_name)) add_track(p, e->d_name);
  }
  closedir(d);
}

static int cmp_track(const void *a, const void *b) {
  return strcasecmp(((const Track *)a)->path, ((const Track *)b)->path);
}

/* ---------------- Decoder ---------------- */
enum { D_NONE, D_MP3, D_FLAC, D_WAV, D_OGG };
static int dtype = D_NONE;
static drmp3 mp3;
static drflac *flac;
static drwav wav;
static stb_vorbis *ogg;
static int d_ch, d_rate;
static double d_total;
static char d_fmt[8];

static void dec_close(void) {
  if (dtype == D_MP3) drmp3_uninit(&mp3);
  else if (dtype == D_FLAC) drflac_close(flac);
  else if (dtype == D_WAV) drwav_uninit(&wav);
  else if (dtype == D_OGG) stb_vorbis_close(ogg);
  dtype = D_NONE;
}

static int dec_open(const char *path) {
  dec_close();
  const char *x = strrchr(path, '.');
  if (!x) return 0;
  d_total = 0;
  if (!strcasecmp(x, ".mp3")) {
    if (!drmp3_init_file(&mp3, path, NULL)) return 0;
    dtype = D_MP3; d_ch = mp3.channels; d_rate = mp3.sampleRate; strcpy(d_fmt, "MP3");
  } else if (!strcasecmp(x, ".flac")) {
    flac = drflac_open_file(path, NULL);
    if (!flac) return 0;
    dtype = D_FLAC; d_ch = flac->channels; d_rate = flac->sampleRate; strcpy(d_fmt, "FLAC");
    if (d_rate > 0) d_total = (double)flac->totalPCMFrameCount / d_rate;
  } else if (!strcasecmp(x, ".wav")) {
    if (!drwav_init_file(&wav, path, NULL)) return 0;
    dtype = D_WAV; d_ch = wav.channels; d_rate = wav.sampleRate; strcpy(d_fmt, "WAV");
    if (d_rate > 0) d_total = (double)wav.totalPCMFrameCount / d_rate;
  } else if (!strcasecmp(x, ".ogg")) {
    int err = 0;
    ogg = stb_vorbis_open_filename(path, &err, NULL);
    if (!ogg) return 0;
    stb_vorbis_info vi = stb_vorbis_get_info(ogg);
    dtype = D_OGG; d_ch = vi.channels; d_rate = vi.sample_rate; strcpy(d_fmt, "OGG");
    d_total = stb_vorbis_stream_length_in_seconds(ogg);
  } else return 0;
  if (d_ch < 1 || d_ch > 2 || d_rate <= 0) { dec_close(); return 0; }
  return 1;
}

/* legge fino a "frames" frame e li restituisce sempre in stereo */
static int dec_read(int16_t *dst, int frames) {
  static int16_t tmp[CH_FR * 2];
  int16_t *t = (d_ch == 2) ? dst : tmp;
  int n = 0;
  switch (dtype) {
    case D_MP3: n = (int)drmp3_read_pcm_frames_s16(&mp3, frames, t); break;
    case D_FLAC: n = (int)drflac_read_pcm_frames_s16(flac, frames, t); break;
    case D_WAV: n = (int)drwav_read_pcm_frames_s16(&wav, frames, t); break;
    case D_OGG: n = stb_vorbis_get_samples_short_interleaved(ogg, d_ch, t, frames * d_ch); break;
    default: return 0;
  }
  if (d_ch == 1) for (int i = 0; i < n; i++) dst[2 * i] = dst[2 * i + 1] = tmp[i];
  return n;
}

static int16_t chunk[CH_FR * 2];
static int chunk_n, chunk_i;
static int next_src(int16_t *f) {
  if (chunk_i >= chunk_n) {
    chunk_n = dec_read(chunk, CH_FR);
    chunk_i = 0;
    if (chunk_n <= 0) { chunk_n = 0; return 0; }
  }
  f[0] = chunk[chunk_i * 2];
  f[1] = chunk[chunk_i * 2 + 1];
  chunk_i++;
  return 1;
}

/* ---------------- Thread audio ---------------- */
static volatile int g_run = 1, g_req = -1, g_paused = 0, g_ended = 0, g_open = 0, g_failed = 0, g_vol = 80;
static volatile uint32_t g_frames = 0;
static volatile double g_total = 0;
static volatile int g_rate = 0;
static char g_fmt[8];

static int audio_thread(SceSize args, void *argp) {
  (void)args; (void)argp;
  int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, GRAIN, OUT_RATE, SCE_AUDIO_OUT_MODE_STEREO);
  static int16_t out[GRAIN * 2];
  int16_t prev[2] = {0, 0}, cur[2] = {0, 0};
  double pos = 0, ratio = 1;
  int eof = 0;

  while (g_run) {
    if (g_req >= 0) {
      int r = g_req;
      g_req = -1;
      g_ended = 0; g_frames = 0; chunk_n = chunk_i = 0; eof = 0; pos = 0;
      g_open = dec_open(tracks[r].path);
      g_failed = !g_open;
      if (g_open) {
        ratio = (double)d_rate / OUT_RATE;
        g_total = d_total; g_rate = d_rate; strcpy(g_fmt, d_fmt);
        if (!next_src(prev)) { dec_close(); g_open = 0; g_failed = 1; }
        else if (!next_src(cur)) { cur[0] = prev[0]; cur[1] = prev[1]; }
      }
    }
    if (!g_open || g_paused) {
      memset(out, 0, sizeof out);
      sceAudioOutOutput(port, out);
      continue;
    }
    int vol = g_vol, done = 0;
    for (int i = 0; i < GRAIN; i++) {
      if (eof) { out[2 * i] = out[2 * i + 1] = 0; continue; }
      int l = prev[0] + (int)((cur[0] - prev[0]) * pos);
      int r = prev[1] + (int)((cur[1] - prev[1]) * pos);
      out[2 * i] = (int16_t)(l * vol * vol / 10000);
      out[2 * i + 1] = (int16_t)(r * vol * vol / 10000);
      done++;
      pos += ratio;
      while (pos >= 1.0) {
        pos -= 1.0;
        prev[0] = cur[0]; prev[1] = cur[1];
        if (!next_src(cur)) { eof = 1; cur[0] = cur[1] = 0; break; }
      }
    }
    sceAudioOutOutput(port, out);
    g_frames += done;
    if (eof) { dec_close(); g_open = 0; g_ended = 1; }
  }
  sceAudioOutReleasePort(port);
  return 0;
}

/* ---------------- Disegno ---------------- */
static uint32_t *cv;

typedef struct { int cw, ch, n; uint16_t *cps; uint8_t *adv; uint8_t *gl; } Font;
static Font fs, fl;

static int load_font(Font *f, const char *path) {
  FILE *fp = fopen(path, "rb");
  if (!fp) return 0;
  uint8_t h[4];
  if (fread(h, 1, 4, fp) != 4) { fclose(fp); return 0; }
  f->cw = h[0]; f->ch = h[1]; f->n = h[2] | (h[3] << 8);
  size_t gs = (size_t)f->n * f->cw * f->ch;
  f->cps = malloc(f->n * 2); f->adv = malloc(f->n); f->gl = malloc(gs);
  int ok = f->cps && f->adv && f->gl
    && fread(f->cps, 2, f->n, fp) == (size_t)f->n
    && fread(f->adv, 1, f->n, fp) == (size_t)f->n
    && fread(f->gl, 1, gs, fp) == gs;
  fclose(fp);
  if (!ok) f->gl = NULL;
  return ok;
}

static inline uint32_t pack(int rgb) {
  return 0xFF000000u | ((rgb & 0xFF) << 16) | (rgb & 0xFF00) | ((rgb >> 16) & 0xFF);
}

static void fill(int x, int y, int w, int h, int rgb) {
  uint32_t c = pack(rgb);
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > SW) w = SW - x;
  if (y + h > SH) h = SH - y;
  for (int j = 0; j < h; j++) {
    uint32_t *row = cv + (y + j) * SW + x;
    for (int i = 0; i < w; i++) row[i] = c;
  }
}

static void disc(int cx, int cy, int r, int rgb) {
  uint32_t c = pack(rgb);
  for (int j = -r; j <= r; j++)
    for (int i = -r; i <= r; i++) {
      int x = cx + i, y = cy + j;
      if (i * i + j * j <= r * r && x >= 0 && x < SW && y >= 0 && y < SH) cv[y * SW + x] = c;
    }
}

static int next_cp(const char **sp) {
  const unsigned char *s = (const unsigned char *)*sp;
  int c = *s, cp = c, len = 1;
  if (!c) return 0;
  if (c >= 0xF0) { cp = c & 7; len = 4; }
  else if (c >= 0xE0) { cp = c & 15; len = 3; }
  else if (c >= 0xC0) { cp = c & 31; len = 2; }
  else if (c >= 0x80) { *sp = (const char *)(s + 1); return '?'; }
  for (int i = 1; i < len; i++) {
    if ((s[i] & 0xC0) != 0x80) { *sp = (const char *)(s + i); return '?'; }
    cp = (cp << 6) | (s[i] & 63);
  }
  *sp = (const char *)(s + len);
  return cp;
}

static int gidx(const Font *f, int cp) {
  int q = 0;
  for (int i = 0; i < f->n; i++) {
    if (f->cps[i] == cp) return i;
    if (f->cps[i] == '?') q = i;
  }
  return q;
}

static int glyph(const Font *f, int gi, int x, int y, int rgb) {
  const uint8_t *g = f->gl + (size_t)gi * f->cw * f->ch;
  int R = (rgb >> 16) & 255, G = (rgb >> 8) & 255, B = rgb & 255;
  for (int j = 0; j < f->ch; j++) {
    int py = y + j;
    if (py < 0 || py >= SH) continue;
    for (int i = 0; i < f->cw; i++) {
      int a = g[j * f->cw + i], px = x + i;
      if (!a || px < 0 || px >= SW) continue;
      uint32_t d = cv[py * SW + px];
      int dr = d & 255, dg = (d >> 8) & 255, db = (d >> 16) & 255;
      dr += ((R - dr) * a) / 255; dg += ((G - dg) * a) / 255; db += ((B - db) * a) / 255;
      cv[py * SW + px] = 0xFF000000u | (db << 16) | (dg << 8) | dr;
    }
  }
  return f->adv[gi];
}

static int text_w(const Font *f, const char *s) {
  int w = 0, cp;
  if (!f->gl) return 0;
  while ((cp = next_cp(&s))) w += f->adv[gidx(f, cp)];
  return w;
}

static int draw_text(const Font *f, int x, int y, int rgb, const char *s, int maxw) {
  if (!f->gl) return 0;
  int x0 = x, dot = gidx(f, '.'), dots = f->adv[dot] * 3, cp;
  int trunc = (maxw > 0 && text_w(f, s) > maxw);
  while ((cp = next_cp(&s))) {
    int gi = gidx(f, cp);
    if (trunc && x + f->adv[gi] > x0 + maxw - dots) {
      for (int k = 0; k < 3; k++) x += glyph(f, dot, x, y, rgb);
      break;
    }
    x += glyph(f, gi, x, y, rgb);
  }
  return x - x0;
}

static void draw_center(const Font *f, int cx, int y, int rgb, const char *s, int maxw) {
  int w = text_w(f, s);
  if (w > maxw) w = maxw;
  draw_text(f, cx - w / 2, y, rgb, s, maxw);
}

/* ---------------- Stato interfaccia ---------------- */
static int sel = 0, scroll = 0, playing = -1, shuffle = 0, repeat = 0;

static void fmt_time(char *b, int s) { snprintf(b, 16, "%d:%02d", s / 60, s % 60); }

static void draw_ui(void) {
  char buf[160], t1[16], t2[16];
  fill(0, 0, SW, SH, C_BG);
  draw_text(&fl, 24, 12, C_TX, "Mia Musica", 0);
  snprintf(buf, sizeof buf, "%d brani", ntracks);
  draw_text(&fs, 936 - text_w(&fs, buf), 24, C_MU, buf, 0);
  fill(24, 64, 912, 1, C_LN);

  if (ntracks == 0) {
    draw_center(&fs, SW / 2, 220, C_TX, "Nessun brano trovato in ux0:music", 880);
    draw_center(&fs, SW / 2, 256, C_MU, "Copia i file (MP3, FLAC, WAV, OGG) con VitaShell e riapri l\xE2\x80\x99" "app.", 880);
  }
  for (int i = 0; i < ROWS; i++) {
    int idx = scroll + i, ry = 76 + i * ROW_H;
    if (idx >= ntracks) break;
    if (idx == sel) { fill(24, ry, 540, ROW_H - 4, C_SF2); fill(24, ry, 4, ROW_H - 4, C_AC); }
    draw_text(&fs, 40, ry + (ROW_H - 4 - fs.ch) / 2, idx == playing ? C_AC : C_TX, tracks[idx].name, 508);
  }
  if (ntracks > ROWS) {
    int bh = (ROWS * ROW_H) * ROWS / ntracks; if (bh < 24) bh = 24;
    int by = 76 + (ROWS * ROW_H - bh) * scroll / (ntracks - ROWS);
    fill(572, 76, 3, ROWS * ROW_H, C_SF2);
    fill(572, by, 3, bh, C_MU);
  }

  fill(660, 80, 200, 200, C_SF2);
  disc(740, 232, 18, C_MU);
  fill(754, 140, 6, 92, C_MU);
  fill(754, 140, 38, 10, C_MU);

  if (playing >= 0) {
    draw_center(&fs, 760, 296, C_TX, tracks[playing].name, 320);
    if (g_open || g_ended) {
      snprintf(buf, sizeof buf, "%s  \xC2\xB7  %.1f kHz", g_fmt, g_rate / 1000.0);
      draw_center(&fs, 760, 324, C_MU, buf, 320);
    }
    int el = (int)(g_frames / OUT_RATE);
    fmt_time(t1, el);
    fill(620, 372, 280, 6, C_SF2);
    double tot = g_total;
    if (tot > 1) {
      fmt_time(t2, (int)tot);
      int w = (int)(280.0 * el / tot); if (w > 280) w = 280;
      fill(620, 372, w, 6, C_AC);
    } else strcpy(t2, "--:--");
    draw_text(&fs, 620, 384, C_MU, t1, 0);
    draw_text(&fs, 900 - text_w(&fs, t2), 384, C_MU, t2, 0);
    const char *st = g_failed ? "Errore: file non riproducibile" : g_paused ? "In pausa" : g_open ? "In riproduzione" : "Fine";
    draw_center(&fs, 760, 420, g_failed ? 0xf09595 : C_AC, st, 320);
  } else {
    draw_center(&fs, 760, 320, C_MU, "Scegli un brano e premi \xE2\x9C\x95", 320);
  }
  snprintf(buf, sizeof buf, "Casuale: %s   \xC2\xB7   Ripeti: %s", shuffle ? "s\xC3\xAC" : "no", repeat == 0 ? "no" : repeat == 1 ? "tutto" : "uno");
  draw_center(&fs, 760, 452, C_MU, buf, 320);
  snprintf(buf, sizeof buf, "Volume %d%%", g_vol);
  draw_center(&fs, 760, 478, C_MU, buf, 320);

  fill(24, 506, 912, 1, C_LN);
  draw_center(&fs, SW / 2, 512, C_MU,
    "\xE2\x9C\x95 Play/Pausa    L R Brano    \xE2\x96\xA1 Casuale    \xE2\x96\xB3 Ripeti    \xE2\x97\x84\xE2\x96\xBA Volume    Start Esci", 912);
}

/* ---------------- Controlli ---------------- */
static int dirty = 1;

static void start_track(int i) {
  if (i < 0 || i >= ntracks) return;
  playing = i; sel = i;
  g_paused = 0; g_failed = 0;
  g_req = i;
  dirty = 1;
}

static void advance(int dir, int autoplay) {
  if (ntracks == 0 || playing < 0) return;
  if (autoplay && repeat == 2) { start_track(playing); return; }
  int n;
  if (shuffle && ntracks > 1 && dir > 0) { do n = rand() % ntracks; while (n == playing); }
  else {
    n = playing + dir;
    if (n >= ntracks) { if (autoplay && repeat == 0) { dirty = 1; return; } n = 0; }
    if (n < 0) n = ntracks - 1;
  }
  start_track(n);
}

int main(void) {
  scan("ux0:music", 0);
  scan("uma0:music", 0);
  qsort(tracks, ntracks, sizeof(Track), cmp_track);
  srand((unsigned)time(NULL));

  load_font(&fs, "app0:font_s.bin");
  load_font(&fl, "app0:font_l.bin");
  cv = malloc(SW * SH * 4);

  SceUID fbuid = sceKernelAllocMemBlock("fb", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 2 * 1024 * 1024, NULL);
  void *fbp = NULL;
  sceKernelGetMemBlockBase(fbuid, &fbp);
  SceDisplayFrameBuf fb;
  memset(&fb, 0, sizeof fb);
  fb.size = sizeof fb; fb.base = fbp; fb.pitch = SW;
  fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
  fb.width = SW; fb.height = SH;
  sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);

  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
  SceUID th = sceKernelCreateThread("audio", audio_thread, 0x10000100, 0x40000, 0, 0, NULL);
  sceKernelStartThread(th, 0, NULL);

  unsigned prev_btn = 0;
  int held_up = 0, held_down = 0;
  uint32_t last_sec = 0xFFFFFFFF;

  while (1) {
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(0, &pad, 1);
    unsigned pr = pad.buttons & ~prev_btn;
    prev_btn = pad.buttons;

    held_up = (pad.buttons & SCE_CTRL_UP) ? held_up + 1 : 0;
    held_down = (pad.buttons & SCE_CTRL_DOWN) ? held_down + 1 : 0;
    if ((pr & SCE_CTRL_UP) || (held_up > 20 && held_up % 4 == 0)) { if (sel > 0) sel--; dirty = 1; }
    if ((pr & SCE_CTRL_DOWN) || (held_down > 20 && held_down % 4 == 0)) { if (sel < ntracks - 1) sel++; dirty = 1; }
    if (pr & SCE_CTRL_CROSS) {
      if (sel == playing && g_open) { g_paused = !g_paused; dirty = 1; }
      else start_track(sel);
    }
    if (pr & SCE_CTRL_RTRIGGER) advance(1, 0);
    if (pr & SCE_CTRL_LTRIGGER) advance(-1, 0);
    if (pr & SCE_CTRL_SQUARE) { shuffle = !shuffle; dirty = 1; }
    if (pr & SCE_CTRL_TRIANGLE) { repeat = (repeat + 1) % 3; dirty = 1; }
    if ((pr & SCE_CTRL_LEFT) && g_vol > 0) { g_vol -= 5; dirty = 1; }
    if ((pr & SCE_CTRL_RIGHT) && g_vol < 100) { g_vol += 5; dirty = 1; }
    if (pr & SCE_CTRL_START) break;

    if (g_ended) { g_ended = 0; advance(1, 1); }

    uint32_t sec = g_frames / OUT_RATE;
    if (sec != last_sec) { last_sec = sec; dirty = 1; }
    if (sel < scroll) scroll = sel;
    if (sel >= scroll + ROWS) scroll = sel - ROWS + 1;

    if (dirty) {
      dirty = 0;
      draw_ui();
      memcpy(fbp, cv, SW * SH * 4);
    }
    sceDisplayWaitVblankStart();
  }

  g_run = 0;
  sceKernelDelayThread(200000);
  sceKernelExitProcess(0);
  return 0;
}
