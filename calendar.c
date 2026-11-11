#include <time.h>

static int calendar_open = 0;
static Window calendar_win;
static Drw *caldrw;      /* dedicated draw context backed by a local pixmap */
static int cal_year, cal_month; /* displayed month, 1..12 */
static int cal_x, cal_y, cal_w, cal_h;

#define CAL_PAD 1
#define CAL_HEADER_H 44
#define CAL_BTN_W 44
#define CAL_WDAY_H 26
#define CAL_CELL_W 64
#define CAL_CELL_H 34
#define CAL_COLS 7
#define CAL_ROWS 6

static int prev_button_rect[4] = {CAL_PAD, CAL_PAD + CAL_BTN_W, CAL_PAD, CAL_PAD + CAL_HEADER_H};
static int next_button_rect[4] = {CAL_PAD * 2 + CAL_CELL_W * CAL_COLS - CAL_PAD - CAL_BTN_W, CAL_PAD * 2 + CAL_CELL_W * CAL_COLS - CAL_PAD, CAL_PAD, CAL_PAD + CAL_HEADER_H};

static const char *cal_month_names[12] = {
  "January", "February", "March", "April", "May", "June",
  "July", "August", "September", "October", "November", "December"
};
static const char *cal_wday_names[7] = {
  "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"
};

static int
cal_first_wday(void)
{
  struct tm t = {0};
  t.tm_year = cal_year - 1900;
  t.tm_mon = cal_month - 1;
  t.tm_mday = 1;
  mktime(&t);
  return t.tm_wday; /* 0 = Sunday .. 6 = Saturday */
}

static int
cal_days_in_month_for(int year, int month)
{
  struct tm t = {0};
  t.tm_year = year - 1900;
  t.tm_mon = month;        /* month after (normalized by mktime) */
  t.tm_mday = 0;           /* day 0 of next month = last of given month */
  mktime(&t);
  return t.tm_mday;
}

static int
cal_days_in_month(void)
{
  return cal_days_in_month_for(cal_year, cal_month);
}

static void
cal_shift(int dir)
{
  cal_month += dir;
  if (cal_month < 1) {
    cal_month = 12;
    cal_year--;
  } else if (cal_month > 12) {
    cal_month = 1;
    cal_year++;
  }
}

static void
cal_text(int x, int y, int w, int h, const char *text, int invert)
{
  unsigned int tw = drw_fontset_getwidth(caldrw, text);
  int tx = x + (w - (int)tw) / 2;
  drw_text(caldrw, tx, y, w, h, 0, text, invert);
}

static void
cal_copy(void)
{
  XCopyArea(dpy, caldrw->drawable, calendar_win, caldrw->gc, 0, 0, cal_w, cal_h, 0, 0);
  XSync(dpy, False);
}

static void
cal_draw(void)
{
  int i, day, first, days;
  char buf[64];

  drw_setscheme(caldrw, scheme[SchemeNorm]);
  drw_rect(caldrw, 0, 0, cal_w, cal_h, 1, 1);

  /* header label */
  snprintf(buf, sizeof buf, "%02d %s, %d - %s", cal_month,
           cal_month_names[cal_month - 1], cal_year, cal_wday_names[cal_first_wday()]);
  drw_setscheme(caldrw, scheme[SchemeNorm]);
  cal_text(CAL_PAD + CAL_BTN_W, CAL_PAD,
           cal_w - 2 * (CAL_PAD + CAL_BTN_W), CAL_HEADER_H, buf, 0);

  /* prev button */
  drw_setscheme(caldrw, scheme[SchemeTagsNorm]);

  drw_rect(caldrw, CAL_PAD, CAL_PAD, CAL_BTN_W, CAL_HEADER_H, 1, 0);
  cal_text(CAL_PAD, CAL_PAD, CAL_BTN_W, CAL_HEADER_H, "<", 0);

  /* next button */
  drw_rect(caldrw, cal_w - CAL_PAD - CAL_BTN_W, CAL_PAD, CAL_BTN_W, CAL_HEADER_H, 1, 0);
  cal_text(cal_w - CAL_PAD - CAL_BTN_W, CAL_PAD, CAL_BTN_W, CAL_HEADER_H, ">", 0);

  /* weekday header row */
  drw_setscheme(caldrw, scheme[SchemeTagsNorm]);
  for (i = 0; i < CAL_COLS; i++)
    cal_text(CAL_PAD + i * CAL_CELL_W, CAL_PAD + CAL_HEADER_H,
             CAL_CELL_W, CAL_WDAY_H, cal_wday_names[i], 0);

  /* date grid: fill all 42 cells with preceding/current/following month dates */
  {
    int py = cal_year, pm = cal_month - 1;
    if (pm < 1) { pm = 12; py--; }
    int pdays = cal_days_in_month_for(py, pm);

    int first = cal_first_wday();
    int days = cal_days_in_month();
    int cell;

    for (cell = 0; cell < CAL_COLS * CAL_ROWS; cell++) {
      int d = cell - first; /* offset from the 1st of the displayed month */
      int daynum, dim;
      int in_month = 1;

      if (d < 0) {        /* previous month */
        daynum = pdays + d + 1;
        dim = 0;
        in_month = 0;
      } else if (d < days) { /* current month */
        daynum = d + 1;
        dim = 1;
      } else {            /* following month */
        daynum = d - days + 1;
        dim = 0;
        in_month = 0;
      }

      int col = cell % CAL_COLS;
      int row = cell / CAL_COLS;
      int cx = CAL_PAD + col * CAL_CELL_W;
      int cy = CAL_PAD + CAL_HEADER_H + CAL_WDAY_H + row * CAL_CELL_H;
      char buf[8];
      snprintf(buf, sizeof buf, "%d", daynum);

      drw_setscheme(caldrw, in_month ? scheme[SchemeNorm] : scheme[SchemeInfoNorm]);
      cal_text(cx, cy, CAL_CELL_W, CAL_CELL_H, buf, 0);
      (void)dim;
    }
  }

  cal_copy();
}

static int test_button_collision(int x, int y, int button_rect[4])
{
  // minx, maxx, miny, maxy
  return x >= button_rect[0] && x < button_rect[1]
    && y >= button_rect[2] && y < button_rect[3];
}

static void
cal_close(void)
{
  if (caldrw) {
    XFreePixmap(dpy, caldrw->drawable);
    XFreeGC(dpy, caldrw->gc);
    free(caldrw);
  }
  caldrw = NULL;
  XDestroyWindow(dpy, calendar_win);
  calendar_open = 0;
}

static void
cal_eventloop(void)
{
  XEvent ev;

  while (calendar_open && !XNextEvent(dpy, &ev)) {
    switch (ev.type) {
    case KeyPress: {
      KeySym ks = XKeycodeToKeysym(dpy, (KeyCode)ev.xkey.keycode, 0);
      if (ks == XK_Escape)
        cal_close();
      else if (ks == XK_Right || ks == XK_l) {
        cal_shift(1);
        cal_draw();
      } else if (ks == XK_Left || ks == XK_h) {
        cal_shift(-1);
        cal_draw();
      }
    } break;
    case ButtonPress: {
      XButtonPressedEvent *b = &ev.xbutton;
      if (b->window != calendar_win)
        break;
      if (test_button_collision(b->x, b->y, prev_button_rect)) {
        cal_shift(-1);
        cal_draw();
      } else if (test_button_collision(b->x, b->y, next_button_rect)) {
        cal_shift(1);
        cal_draw();
      } else
        cal_close();
    } break;
    case Expose:
      if (ev.xexpose.count == 0)
        cal_draw();
      break;
    }
  }
}

void
calendar(const Arg *arg)
{
  time_t now = time(NULL);
  struct tm *lt = localtime(&now);

  (void)arg;
  if (calendar_open) {
    cal_close();
    return;
  }

  calendar_open = 1;
  cal_year = lt->tm_year + 1900;
  cal_month = lt->tm_mon + 1;

  cal_w = CAL_PAD * 2 + CAL_CELL_W * CAL_COLS;
  cal_h = CAL_PAD * 2 + CAL_HEADER_H + CAL_WDAY_H + CAL_CELL_H * CAL_ROWS;
  cal_x = selmon->mx + selmon->mw - cal_w - 20;
  cal_y = selmon->my + 30;

  calendar_win = XCreateSimpleWindow(dpy, root, cal_x, cal_y, cal_w, cal_h,
                                     2, WhitePixel(dpy, screen), BlackPixel(dpy, screen));
  XSetStandardProperties(dpy, calendar_win, "Calendar", "Calendar", None, NULL, 0, NULL);
  XSelectInput(dpy, calendar_win, ButtonPressMask|KeyPressMask|ExposureMask);
  XMapRaised(dpy, calendar_win);

  caldrw = drw_create(dpy, screen, root, cal_w, cal_h);
  drw_setfontset(caldrw, drw->fonts); /* shared fontset, freed by main cleanup */
  drw_setscheme(caldrw, scheme[SchemeNorm]);

  cal_draw();
  cal_eventloop();
}
