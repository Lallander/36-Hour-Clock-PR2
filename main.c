/* ========================================================================== *
 *  Heximal Metric Watchface for Pebble Round 2 (PR2)                         *
 * -------------------------------------------------------------------------- *
 *                                                                            *
 *  Displays both heximal (base-6) metric time and standard 12/24-hour time   *
 *  on a circular analog-style dial optimized for the Pebble Round display.   *
 *                                                                            *
 *  HEXIMAL METRIC TIME SYSTEM                                                *
 *  =========================                                                 *
 *                                                                            *
 *  In heximal (senary) notation, the digits are 0-5. The number "100" in    *
 *  base 6 equals 36 in decimal. The metric day is thus divided as follows:   *
 *                                                                            *
 *    1 day                = 100₆ hex hours  = 36₁₀ hours                    *
 *    1 hex hour           = 100₆ hex minutes = 36₁₀ minutes                 *
 *    1 hex minute         = 100₆ hex seconds = 36₁₀ seconds                 *
 *    Total hex min/day    = 10000₆           = 1296₁₀                       *
 *                                                                            *
 *  Since a standard day has 86400 seconds:                                   *
 *    hex_minutes = (seconds_since_midnight * 3) / 200                        *
 *                                                                            *
 *  The dial displays a single "span" at a time (1/6 of the day, equal to   *
 *  10₆ hex hours = 6₁₀ hours). The dial face shows hour positions 0-5, and  *
 *  the red hand sweeps one full revolution per span (216 hex minutes). Five  *
 *  dots below the hex time indicate which span (0-5) is current — this is   *
 *  effectively the sixes place of the hour, since each span = 6 hex hours.  *
 *                                                                            *
 *  HEXIMAL METRIC DATE (per xanthir.com/b54c0)                              *
 *  ================================================                          *
 *                                                                            *
 *  The year is divided into 10 (14₆) hex months of 36 (100₆) days each,    *
 *  for 360 days total. The remaining 5 days (6 on leap years) form an       *
 *  extra week at the end of December (month 10 = 14₆), giving December      *
 *  41 (105₆) days in a normal year, 42 on a leap year. All other months    *
 *  are exactly 100₆ days. Days are 0-indexed (00₆-55₆), consistent with   *
 *  heximal time (hours/minutes also start at 00₆). December's extra-week    *
 *  days are 100₆-104₆/105₆. Same-year date math is trivial: months are     *
 *  always 300₆ days apart.                                                  *
 *                                                                            *
 *  DISPLAY LAYOUT (Pebble Round 180x180)                                     *
 *  =====================================                                     *
 *                                                                            *
 *    Outer ring ............ Hour tick marks & numerals (0-5 per span)       *
 *    Mid-channel ........... Half-hour triangles & minute ticks              *
 *    Sweeping red hand ..... Current position within the span                *
 *    Top center ............ Heximal metric date (MM.DD)                     *
 *    Upper center ......... Heximal metric time (HH:MM)                      *
 *    Center ............... Span indicator dots (which of 6 spans we're in) *
 *    Left of center ....... Bluetooth indicator ("BT")                       *
 *    Right of center ...... Battery gauge (in base six notation)             *
 *    Lower center ......... Standard time (12h or 24h)                       *
 *    Bottom center ........ Standard date (DD MON)                           *
 *                                                                            *
 * ========================================================================== */

#include <pebble.h>

/* ========================================================================== *
 *  CONSTANTS                                                                  *
 * ========================================================================== */

/* Dial geometry (radii in pixels from center) */
#define RADIUS_OUTER_EDGE       130     /* Outermost decorative ring          */
#define RADIUS_HOUR_OUTER_TICK  121     /* Outer end of hour dash             */
#define RADIUS_HOUR_INNER_TICK   93     /* Inner end of hour dash             */
#define RADIUS_TRACK_OUTER      121     /* Outer edge of tick track ring      */
#define RADIUS_TRACK_INNER       88     /* Inner edge of tick track ring      */
#define RADIUS_MID_CHANNEL      107     /* Center-line of the mid-channel     */
#define RADIUS_HAND_TIP          96     /* Tip of the sweeping hand           */
#define RADIUS_HAND_BASE        130     /* Base of the sweeping hand (edge)   */
#define RADIUS_HAND_TAIL        140     /* Counterweight tail beyond the edge */

/* Angular spacing: 36 positions around the dial = TRIG_MAX_ANGLE / 36 */
#define ANGLE_PER_POSITION      1820    /* 65536 / 36 ≈ 1820.44               */

/* Heximal time arithmetic */
#define HEX_MINUTES_PER_HOUR    36
#define HEX_MINUTES_PER_SPAN   216     /* 6 hours * 36 minutes               */
#define HEX_MINUTES_PER_DAY   1296     /* 36 hours * 36 minutes              */

/* Span dots */
#define SPAN_DOT_COUNT           5
#define SPAN_DOT_RADIUS          4
#define SPAN_DOT_SPACING        13
#define SPAN_DOT_START_OFFSET   39     /* Offset from center to first dot    */

/* String buffer sizes */
#define BUF_NUMERAL              4     /* Hour numeral "0"-"5"               */
#define BUF_HEX_TIME             8     /* Hex time "55:55"                   */
#define BUF_HEX_DATE            10     /* Hex date "14.110" (Dec leap day)   */
#define BUF_STD_TIME            16     /* Std time "12:00 PM"               */
#define BUF_STD_DATE            16     /* Std date "31 DEC"                  */
#define BUF_BT                   4     /* Bluetooth "BT" or " "              */

/* Month name lookup table */
static const char *s_month_names[] = {
  "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
  "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"
};

/* ========================================================================== *
 *  STATIC STATE                                                               *
 * ========================================================================== */

/* Window and layers */
static Window *s_main_window;
static Layer  *s_clock_layer;

/* Fonts */
static GFont s_numeral_font;       /* Hour numerals on the dial           */
static GFont s_time_font;          /* Heximal time display                */
static GFont s_std_time_font;      /* Standard time (smaller to fit ring) */
static GFont s_date_font;          /* Date displays (hex & standard)      */
static GFont s_indicator_font;     /* Small indicators (BT, battery)      */

/* Time state — used to avoid redundant redraws */
static uint32_t s_current_hex_minutes = 9999;  /* Force initial draw      */
static int      s_last_std_minute    = -1;     /* Force initial draw      */

/* String buffers (properly sized arrays instead of individual chars) */
static char s_numeral_buf    [BUF_NUMERAL];
static char s_hex_time_buf   [BUF_HEX_TIME];
static char s_hex_date_buf   [BUF_HEX_DATE];
static char s_std_time_buf   [BUF_STD_TIME];
static char s_std_date_buf   [BUF_STD_DATE];
static char s_bt_buf         [BUF_BT];

/* ========================================================================== *
 *  HELPERS                                                                    *
 * ========================================================================== */

/**
 * Compute a GPoint on the circumference of a circle at the given angle.
 *
 * @param center   Center of the circle
 * @param angle    Pebble angle (0 = 12 o'clock, increases clockwise)
 * @param radius   Distance from center
 * @return         GPoint at (center + radius * direction(angle))
 */
static GPoint point_at_angle(GPoint center, int32_t angle, uint16_t radius) {
  return GPoint(
    center.x + (sin_lookup(angle) * radius / 65536),
    center.y - (cos_lookup(angle) * radius / 65536)
  );
}

/**
 * Convert a decimal value (0-35) to two base-6 digit characters.
 * E.g., 0 -> "00", 5 -> "05", 35 -> "55"
 *
 * @param value    Decimal value to convert (0-35)
 * @param tens     Output: high base-6 digit (0-5)
 * @param ones     Output: low base-6 digit (0-5)
 */
static void decimal_to_hex_pair(uint32_t value, int *tens, int *ones) {
  *tens = value / 6;
  *ones = value % 6;
}

/**
 * Get the abbreviated month name for a zero-based month index (0-11).
 */
static const char *month_name(int index) {
  if (index >= 0 && index < 12) return s_month_names[index];
  return "???";
}

/* ========================================================================== *
 *  TICK HANDLER                                                               *
 * ========================================================================== */

/**
 * Called once per second. Converts the current standard time to heximal
 * metric minutes and triggers a redraw only when the display would change.
 *
 * The hex time only changes when the hex minute changes (~every 66.7 std
 * seconds), but we also redraw on standard minute boundaries so the 12/24h
 * display stays current.
 */
static void handle_tick(struct tm *tick_time, TimeUnits units_changed) {
  /* Total seconds since midnight in standard time */
  uint32_t std_seconds = (tick_time->tm_hour * 3600)
                       + (tick_time->tm_min  *   60)
                       + tick_time->tm_sec;

  /* Convert to heximal metric minutes:
   *   hex_minutes = std_seconds * 1296 / 86400 = std_seconds * 3 / 200  */
  uint32_t hex_min = (std_seconds * 3) / 200;

  /* Clamp to valid range (safety; max is 1295) */
  if (hex_min >= HEX_MINUTES_PER_DAY) {
    hex_min = HEX_MINUTES_PER_DAY - 1;
  }

  /* Redraw only when something visible changes */
  if (hex_min != s_current_hex_minutes || tick_time->tm_min != s_last_std_minute) {
    s_current_hex_minutes = hex_min;
    s_last_std_minute     = tick_time->tm_min;
    layer_mark_dirty(s_clock_layer);
  }
}

/* ========================================================================== *
 *  DRAWING ROUTINES                                                           *
 * ========================================================================== */

/* -------------------------------------------------------------------------- *
 *  Background                                                                 *
 * -------------------------------------------------------------------------- */

/**
 * Fill the layer with white and draw the main track circle.
 */
static void draw_background(GContext *ctx, GRect bounds) {
  graphics_context_set_fill_color(ctx, GColorWhite);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  /* Main tick-track ring */
  GPoint center = grect_center_point(&bounds);
  graphics_context_set_stroke_color(ctx, GColorBlack);
  graphics_context_set_stroke_width(ctx, 2);
  graphics_draw_circle(ctx, center, RADIUS_TRACK_INNER);

  /* Decorative outer ring — a thin circle at the very edge */
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_circle(ctx, center, RADIUS_OUTER_EDGE);
}

/* -------------------------------------------------------------------------- *
 *  Dial tick marks, triangles, and hour numerals                              *
 * -------------------------------------------------------------------------- */

/**
 * Draw all 36 positions around the dial:
 *   - Every 6th position: hour numeral + inner/outer dash marks
 *   - Every 3rd position (not hour): half-hour triangle marker
 *   - Remaining positions: small tick marks
 */
static void draw_dial_marks(GContext *ctx, GPoint center) {
  for (int i = 0; i < 36; i++) {
    int32_t angle = i * ANGLE_PER_POSITION;
    bool is_hour     = (i % 6 == 0);
    bool is_half_hour = (i % 6 == 3);

    /* --- Minor tick marks (not on hour or half-hour positions) --- */
    if (!is_hour && !is_half_hour) {
      graphics_context_set_stroke_width(ctx, (i % 2 == 0) ? 2 : 1);
      graphics_draw_line(ctx,
        point_at_angle(center, angle, RADIUS_MID_CHANNEL - 6),
        point_at_angle(center, angle, RADIUS_MID_CHANNEL + 6)
      );
    }

    /* --- Half-hour triangular markers --- */
    if (is_half_hour) {
      int32_t left_ang  = angle - 500;
      int32_t right_ang = angle + 500;

      GPoint tip     = point_at_angle(center, angle,     RADIUS_MID_CHANNEL - 8);
      GPoint b_left  = point_at_angle(center, left_ang,  RADIUS_MID_CHANNEL + 10);
      GPoint b_right = point_at_angle(center, right_ang, RADIUS_MID_CHANNEL + 10);

      GPoint points[3] = { tip, b_left, b_right };
      GPathInfo tri_info = { .num_points = 3, .points = points };
      GPath *tri_path = gpath_create(&tri_info);

      graphics_context_set_fill_color(ctx, GColorBlack);
      gpath_draw_filled(ctx, tri_path);
      gpath_destroy(tri_path);
    }

    /* --- Hour numerals and dash marks --- */
    if (is_hour) {
      /* Numeral (0-5) centered on the mid-channel */
      int hour_value = i / 6;
      snprintf(s_numeral_buf, BUF_NUMERAL, "%d", hour_value);

      GPoint text_center = point_at_angle(center, angle, RADIUS_MID_CHANNEL);
      GRect text_bounds = GRect(text_center.x - 16, text_center.y - 20, 32, 34);

      graphics_context_set_text_color(ctx, GColorBlack);
      graphics_draw_text(ctx, s_numeral_buf, s_numeral_font, text_bounds,
                         GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);

      /* Outer dash (from outer edge inward) */
      graphics_context_set_stroke_width(ctx, 2);
      graphics_draw_line(ctx,
        point_at_angle(center, angle, RADIUS_OUTER_EDGE),
        point_at_angle(center, angle, RADIUS_HOUR_OUTER_TICK)
      );

      /* Inner dash (from track inner edge inward) */
      graphics_draw_line(ctx,
        point_at_angle(center, angle, RADIUS_TRACK_INNER),
        point_at_angle(center, angle, RADIUS_HOUR_INNER_TICK)
      );
    }
  }
}

/* -------------------------------------------------------------------------- *
 *  Sweeping hand                                                              *
 * -------------------------------------------------------------------------- */

/**
 * Draw the red sweeping hand that indicates the current position within
 * the active span. The hand sweeps one full revolution per span (216 hex
 * minutes). A small counterweight circle is drawn beyond the outer edge.
 */
static void draw_hand(GContext *ctx, GPoint center, uint32_t hex_minutes) {
  uint32_t minute_of_revolution = hex_minutes % HEX_MINUTES_PER_SPAN;
  int32_t hand_angle = (TRIG_MAX_ANGLE * minute_of_revolution) / HEX_MINUTES_PER_SPAN;

  /* Main hand: from the outer edge inward toward center */
  GPoint hand_base = point_at_angle(center, hand_angle, RADIUS_HAND_BASE);
  GPoint hand_tip  = point_at_angle(center, hand_angle, RADIUS_HAND_TIP);

  graphics_context_set_stroke_color(ctx, GColorRed);
  graphics_context_set_stroke_width(ctx, 5);
  graphics_draw_line(ctx, hand_base, hand_tip);

  /* Counterweight: a small filled circle beyond the outer edge */
  GPoint tail = point_at_angle(center, hand_angle, RADIUS_HAND_TAIL);
  graphics_context_set_fill_color(ctx, GColorRed);
  graphics_fill_circle(ctx, tail, 3);
}

/* -------------------------------------------------------------------------- *
 *  Heximal metric date & time                                                 *
 * -------------------------------------------------------------------------- */

/**
 * Draw the heximal metric date (MM.DD) and heximal metric time (HH:MM).
 * Both are rendered in the upper half of the dial.
 */
static void draw_hex_displays(GContext *ctx, GPoint center,
                              uint32_t hex_minutes, struct tm *tick_time) {
  /* --- Heximal metric date --- */
  /* Per the xanthir.com/b54c0 heximal calendar spec:
   *   - Months 1-9 have exactly 36 (100₆) days each (days 0-323)
   *   - Month 10 (December) has 41 days (105₆) in normal years,
   *     42 days (110₆) in leap years (days 324-364/365)
   *   - This avoids the off-by-one problems of simple 36-day division
   *     and matches the spec's "extra week at end of December" approach. */
  uint32_t yday = (uint32_t)tick_time->tm_yday;  /* 0-365 */
  uint32_t metric_month, metric_day;

  if (yday < 324) {
    /* Days 0-323: months 1-9, each exactly 100₆ (36) days */
    metric_month = (yday / 36) + 1;       /* 1-9 */
    metric_day   = (yday % 36) + 1;       /* 1-36 */
  } else {
    /* Days 324+: December (month 10), with its extra week */
    metric_month = 10;                    /* 14₆ */
    metric_day   = (yday - 324) + 37;     /* 37-41 (42 on leap) */
  }

  /* Convert month and day to base-6 digit pairs for display.
   * Note: month 10 requires two hex digits ("14"), and December
   * days 37-42 require three hex digits ("101"-"110"). */
  int m_tens, m_ones, d_hundreds, d_tens, d_ones;
  decimal_to_hex_pair(metric_month, &m_tens, &m_ones);
  d_hundreds = metric_day / 36;
  d_tens     = (metric_day % 36) / 6;
  d_ones     = metric_day % 6;

  if (d_hundreds > 0) {
    /* December days 37-42: display as 3-digit hex day (101₆-110₆) */
    snprintf(s_hex_date_buf, BUF_HEX_DATE, "%d%d.%d%d%d",
             m_tens, m_ones, d_hundreds, d_tens, d_ones);
  } else {
    /* Normal days 1-36: display as 2-digit hex day (01₆-55₆) */
    snprintf(s_hex_date_buf, BUF_HEX_DATE, "%d%d.%d%d",
             m_tens, m_ones, d_tens, d_ones);
  }

  GRect hex_date_bounds = GRect(center.x - 50, center.y - 74, 100, 16);
  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, s_hex_date_buf, s_date_font, hex_date_bounds,
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);

  /* --- Heximal metric time --- */
  /* Total hex minutes broken into hex hours (0-35) and hex minutes (0-35),
   * each displayed as two base-6 digits. */
  uint32_t hex_hours   = hex_minutes / HEX_MINUTES_PER_HOUR;
  uint32_t hex_mins_hr = hex_minutes % HEX_MINUTES_PER_HOUR;

  int h_tens, h_ones, min_tens, min_ones;
  decimal_to_hex_pair(hex_hours,   &h_tens, &h_ones);
  decimal_to_hex_pair(hex_mins_hr, &min_tens, &min_ones);

  snprintf(s_hex_time_buf, BUF_HEX_TIME, "%d%d:%d%d", h_tens, h_ones, min_tens, min_ones);

  GRect hex_time_bounds = GRect(center.x - 50, center.y - 48, 100, 32);
  graphics_draw_text(ctx, s_hex_time_buf, s_time_font, hex_time_bounds,
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
}

/* -------------------------------------------------------------------------- *
 *  Span progress dots                                                         *
 * -------------------------------------------------------------------------- */

/**
 * Draw 5 dots indicating which span (0-5) of the day is current.
 * Each span = 10₆ hex hours = 6₁₀ hours. The dots represent the sixes
 * place of the hex hour. Filled dark dots = completed spans; outlined
 * light dots = future spans. The current span is the last filled dot.
 * (When span == 0, no dots are filled — we are in the first span.)
 */
static void draw_span_dots(GContext *ctx, GPoint center, uint8_t current_span) {
  uint16_t dot_y = center.y - 2;

  for (int s = 1; s <= SPAN_DOT_COUNT; s++) {
    uint16_t dot_x = (center.x - SPAN_DOT_START_OFFSET) + (s * SPAN_DOT_SPACING);
    GPoint dot_pos = GPoint(dot_x, dot_y);

    if (s <= current_span) {
      /* Completed span — filled dark circle */
      graphics_context_set_fill_color(ctx, GColorDarkGray);
      graphics_fill_circle(ctx, dot_pos, SPAN_DOT_RADIUS);
    } else {
      /* Future span — outlined light circle */
      graphics_context_set_stroke_color(ctx, GColorLightGray);
      graphics_context_set_stroke_width(ctx, 1);
      graphics_draw_circle(ctx, dot_pos, SPAN_DOT_RADIUS);
    }
  }
}

/* -------------------------------------------------------------------------- *
 *  Status indicators (Bluetooth, Battery)                                     *
 * -------------------------------------------------------------------------- */

/**
 * Draw the Bluetooth connection indicator on the left and the battery
 * gauge on the right, flanking the center of the dial.
 */
static void draw_status_indicators(GContext *ctx, GPoint center) {
  /* --- Bluetooth indicator --- */
  bool connected = bluetooth_connection_service_peek();
  snprintf(s_bt_buf, BUF_BT, "%s", connected ? "BT" : " ");

  GRect bt_bounds = GRect(center.x - 78, center.y - 8, 24, 16);
  graphics_context_set_text_color(ctx, connected ? GColorBlack : GColorLightGray);
  graphics_draw_text(ctx, s_bt_buf, s_indicator_font, bt_bounds,
                     GTextOverflowModeWordWrap, GTextAlignmentLeft, NULL);

  /* --- Battery gauge --- */
  BatteryChargeState charge = battery_state_service_peek();
  uint16_t bat_x = center.x + 56;
  uint16_t bat_y = center.y - 6;

  /* Battery body (outline) */
  graphics_context_set_stroke_color(ctx, GColorBlack);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_rect(ctx, GRect(bat_x, bat_y, 18, 10));

  /* Battery terminal nub */
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, GRect(bat_x + 18, bat_y + 3, 2, 4), 0, GCornerNone);

  /* Battery fill level */
  uint16_t fill_width = (charge.charge_percent * 16) / 100;
  if (fill_width > 0) {
    graphics_fill_rect(ctx, GRect(bat_x + 1, bat_y + 1, fill_width, 8),
                       0, GCornerNone);
  }

  /* Battery level expressed as heximal percentage (00₆–100₆).
   * In heximal metric, 100₆ = 36₁₀ = full. The charge is mapped
   * from 0-100 decimal to 0-36, then displayed in base-6:
   *   0%   → 00₆   (empty)
   *   50%  → 30₆   (half)
   *   100% → 100₆  (full)  */
  static char s_bat_pct_buf[8];
  int hex_charge = (charge.charge_percent * 36) / 100;
  if (hex_charge >= 36) {
    snprintf(s_bat_pct_buf, sizeof(s_bat_pct_buf), "100%%");
  } else {
    int b_tens = hex_charge / 6;
    int b_ones = hex_charge % 6;
    snprintf(s_bat_pct_buf, sizeof(s_bat_pct_buf), "%d%d%%", b_tens, b_ones);
  }
  GRect pct_bounds = GRect(bat_x - 6, bat_y + 11, 30, 12);
  graphics_context_set_text_color(ctx, GColorDarkGray);
  graphics_draw_text(ctx, s_bat_pct_buf, s_indicator_font, pct_bounds,
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
}

/* -------------------------------------------------------------------------- *
 *  Standard time & date                                                       *
 * -------------------------------------------------------------------------- */

/**
 * Draw the standard 12-hour or 24-hour time and the standard date
 * (day month-name) in the lower half of the dial.
 */
static void draw_standard_displays(GContext *ctx, GPoint center,
                                   struct tm *tick_time) {
  /* --- Standard time --- */
  if (clock_is_24h_style()) {
    snprintf(s_std_time_buf, BUF_STD_TIME, "%02d:%02d",
             tick_time->tm_hour, tick_time->tm_min);
  } else {
    int display_hour = tick_time->tm_hour % 12;
    if (display_hour == 0) display_hour = 12;
    snprintf(s_std_time_buf, BUF_STD_TIME, "%d:%02d %s",
             display_hour, tick_time->tm_min,
             (tick_time->tm_hour >= 12) ? "PM" : "AM");
  }

  GRect std_time_bounds = GRect(center.x - 70, center.y + 18, 140, 26);
  graphics_context_set_text_color(ctx, GColorBlack);
  graphics_draw_text(ctx, s_std_time_buf, s_std_time_font, std_time_bounds,
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);

  /* --- Standard date --- */
  snprintf(s_std_date_buf, BUF_STD_DATE, "%d %s",
           tick_time->tm_mday, month_name(tick_time->tm_mon));

  GRect std_date_bounds = GRect(center.x - 50, center.y + 56, 100, 16);
  graphics_draw_text(ctx, s_std_date_buf, s_date_font, std_date_bounds,
                     GTextOverflowModeWordWrap, GTextAlignmentCenter, NULL);
}

/* -------------------------------------------------------------------------- *
 *  Decorative elements                                                        *
 * -------------------------------------------------------------------------- */

/**
 * Draw subtle decorative rings to give the watchface a more refined,
 * instrument-like appearance. These thin arcs frame the inner display area
 * and add visual depth without cluttering the small round display.
 */
static void draw_decorations(GContext *ctx, GPoint center) {
  /* Inner ring framing the text area — sits between dial and content */
  graphics_context_set_stroke_color(ctx, GColorLightGray);
  graphics_context_set_stroke_width(ctx, 1);
  graphics_draw_circle(ctx, center, 72);

  /* Subtle separator lines framing the center text region */
  /* Top separator: thin line above the hex time */
  graphics_draw_line(ctx,
    GPoint(center.x - 44, center.y - 34),
    GPoint(center.x + 44, center.y - 34));

  /* Bottom separator: thin line below the span dots */
  graphics_draw_line(ctx,
    GPoint(center.x - 44, center.y + 8),
    GPoint(center.x + 44, center.y + 8));
}

/* ========================================================================== *
 *  CLOCK LAYER UPDATE PROC                                                    *
 * ========================================================================== */

/**
 * Master drawing routine. Called whenever the clock layer is marked dirty.
 * Delegates to the individual drawing routines above for clarity.
 */
static void clock_layer_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  GPoint center = grect_center_point(&bounds);

  /* Get current time for date displays */
  time_t now = time(NULL);
  struct tm *tick_time = localtime(&now);

  /* Decompose hex minutes into components */
  uint32_t hex_minutes          = s_current_hex_minutes;
  uint32_t hex_hours_today      = hex_minutes / HEX_MINUTES_PER_HOUR;
  uint8_t  current_span         = hex_hours_today / 6;

  /* Draw all elements in z-order (back to front) */
  draw_background(ctx, bounds);
  draw_decorations(ctx, center);
  draw_dial_marks(ctx, center);
  draw_hand(ctx, center, hex_minutes);
  draw_hex_displays(ctx, center, hex_minutes, tick_time);
  draw_span_dots(ctx, center, current_span);
  draw_status_indicators(ctx, center);
  draw_standard_displays(ctx, center, tick_time);
}

/* ========================================================================== *
 *  WINDOW LIFECYCLE                                                           *
 * ========================================================================== */

/**
 * Window load handler — create layers, load fonts, subscribe to tick timer.
 */
static void main_window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(window_layer);

  /* Load system fonts */
  s_numeral_font   = fonts_get_system_font(FONT_KEY_BITHAM_30_BLACK);
  s_time_font      = fonts_get_system_font(FONT_KEY_BITHAM_30_BLACK);
  s_std_time_font  = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  s_date_font      = fonts_get_system_font(FONT_KEY_GOTHIC_14);
  s_indicator_font = fonts_get_system_font(FONT_KEY_GOTHIC_14);

  /* Create the clock drawing layer */
  s_clock_layer = layer_create(bounds);
  layer_set_update_proc(s_clock_layer, clock_layer_update_proc);
  layer_add_child(window_layer, s_clock_layer);

  /* Perform an initial time calculation so the display is correct on launch */
  time_t startup = time(NULL);
  struct tm *tick_time = localtime(&startup);
  handle_tick(tick_time, SECOND_UNIT);

  /* Subscribe to per-second tick events */
  tick_timer_service_subscribe(SECOND_UNIT, handle_tick);
}

/**
 * Window unload handler — destroy layers and unsubscribe from tick timer.
 */
static void main_window_unload(Window *window) {
  tick_timer_service_unsubscribe();
  layer_destroy(s_clock_layer);
}

/* ========================================================================== *
 *  APP LIFECYCLE                                                              *
 * ========================================================================== */

/**
 * Initialize the app: create the main window and set its handlers.
 */
static void init(void) {
  s_main_window = window_create();
  window_set_window_handlers(s_main_window, (WindowHandlers) {
    .load   = main_window_load,
    .unload = main_window_unload,
  });
  window_stack_push(s_main_window, true);
}

/**
 * Clean up: destroy the main window.
 */
static void deinit(void) {
  window_destroy(s_main_window);
}

/**
 * Entry point — initialize, run the event loop, then clean up.
 */
int main(void) {
  init();
  app_event_loop();
  deinit();
}
