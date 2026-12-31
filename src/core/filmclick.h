#pragma once
/* A desktop's double click on a film (main.c): full screen and back, but only when its first press was on the bare
   picture. On a button, the bar or an open list the second press is a click like any other: "Audio later" pressed
   quickly three times is three steps. The player says where a press landed (player_press_bare). */
typedef struct {
  int bare; /* the last press was on the bare picture */
  int eat; /* the press that switched: its release is nobody's */
} FilmClick;

/* a press, before it is handed on: 1 when it is the double click's second one (switch, and hand nothing on) */
static inline int fc_down(FilmClick *f, int clicks, int film) {
  int full = film && clicks == 2 && f->bare;
  f->bare = 0;
  f->eat = full;
  return full;
}
/* the press was handed on: where it landed */
static inline void fc_landed(FilmClick *f, int bare) {
  f->bare = bare;
}
/* a release: 1 when it belongs to the press that switched */
static inline int fc_up(FilmClick *f) {
  int eat = f->eat;
  f->eat = 0;
  return eat;
}
