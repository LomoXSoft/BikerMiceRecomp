#include "music.h"
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define STB_VORBIS_NO_PUSHDATA_API
#include "../../third_party/stb_vorbis.c"
#undef L
#undef C
#undef R

typedef struct { char path[1200]; bool wav, once; } Song;
static Song s_songs[256];

static int s_open = -1; // song the decoder below belongs to
static stb_vorbis *s_ogg;
static s16 *s_wav; // stereo
static int s_len, s_rate;
static double s_pos; // next output position, in source samples
enum { CHUNK = 2048 };
static s16 s_buf[CHUNK][2];
static int s_buf_start, s_buf_len; // decoded window of the ogg stream

int music_init(const char *dir) {
  static const struct { const char *ext; bool wav, once; } kinds[] = {
    {"ogg", false, false}, {"wav", true, false}, {"once.ogg", false, true}, {"once.wav", true, true}};
  int found = 0;
  for (int id = 1; id < 256; id++)
    for (int k = 0; k < 4; k++) {
      char path[1200];
      snprintf(path, sizeof path, "%s%02x.%s", dir, id, kinds[k].ext);
      FILE *f = fopen(path, "rb");
      if (!f) continue;
      fclose(f);
      strcpy(s_songs[id].path, path);
      s_songs[id].wav = kinds[k].wav;
      s_songs[id].once = kinds[k].once;
      g_opt.mute_song[id] = true;
      found++;
      break;
    }
  return found;
}

static void close_song(void) {
  if (s_ogg) stb_vorbis_close(s_ogg);
  SDL_free(s_wav);
  s_ogg = NULL;
  s_wav = NULL;
  s_len = s_buf_len = 0;
}

static bool open_song(int id) {
  close_song();
  s_open = id;
  const Song *song = &s_songs[id];
  if (song->wav) {
    SDL_AudioSpec spec;
    Uint8 *data;
    Uint32 bytes;
    if (!SDL_LoadWAV(song->path, &spec, &data, &bytes)) goto bad;
    SDL_AudioCVT cvt;
    int r = SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq, AUDIO_S16SYS, 2, spec.freq);
    if (r < 0 || !(s_wav = SDL_malloc((size_t)bytes * SDL_max(cvt.len_mult, 1)))) { SDL_FreeWAV(data); goto bad; }
    memcpy(s_wav, data, bytes);
    SDL_FreeWAV(data);
    if (r) { cvt.buf = (Uint8 *)s_wav; cvt.len = (int)bytes; SDL_ConvertAudio(&cvt); bytes = cvt.len_cvt; }
    s_rate = spec.freq;
    s_len = (int)(bytes / 4);
  } else {
    int err;
    if (!(s_ogg = stb_vorbis_open_filename(song->path, &err, NULL))) goto bad;
    s_rate = (int)stb_vorbis_get_info(s_ogg).sample_rate;
    s_len = (int)stb_vorbis_stream_length_in_samples(s_ogg);
  }
  if (s_len > 0) return true;
bad:
  SDL_Log("cannot play %s, using the original music", song->path);
  close_song();
  g_opt.mute_song[id] = false;
  return false;
}

static const s16 *sample_at(int i) {
  static const s16 silence[2];
  if (i >= s_len) { if (s_songs[s_open].once) return silence; i %= s_len; }
  if (s_wav) return s_wav + i * 2;
  if (i < s_buf_start || i >= s_buf_start + s_buf_len) {
    if (i != s_buf_start + s_buf_len || !s_buf_len) stb_vorbis_seek(s_ogg, (unsigned)i);
    s_buf_start = i;
    s_buf_len = stb_vorbis_get_samples_short_interleaved(s_ogg, 2, s_buf[0], CHUNK * 2);
    if (s_buf_len <= 0) { s_buf_len = 0; return silence; }
  }
  return s_buf[i - s_buf_start];
}

void music_mix(s16 *out, int frames, int rate, int volume) {
  int id = g.music.song;
  if (!g.music.playing || !g_opt.mute_song[id]) return;
  if (id != s_open && !open_song(id)) return;
  // The machine knows how far the song has progressed. Follow it only when we are
  // clearly elsewhere: after a restart, a loaded state or rewinding.
  double want = (double)g.music.pos / AUDIO_RATE * s_rate, step = (double)s_rate / rate;
  if (fabs(want - frames * step - s_pos) > 0.15 * s_rate) s_pos = SDL_max(0, want - frames * step);
  double gain = volume / 100.0 * (g.music.fade ? (double)g.music.fade / MUSIC_FADE_SAMPLES : 1);
  for (int k = 0; k < frames; k++, s_pos += step) {
    int i = (int)s_pos;
    double t = s_pos - i;
    s16 a[2] = {sample_at(i)[0], sample_at(i)[1]};
    const s16 *b = sample_at(i + 1);
    for (int c = 0; c < 2; c++) out[k * 2 + c] = (s16)SDL_clamp(out[k * 2 + c] + (a[c] + (b[c] - a[c]) * t) * gain, -32768, 32767);
  }
}
