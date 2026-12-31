#define _POSIX_C_SOURCE 200809L // so the compiler gives access to special vars and func

//standard 
#include <stdbool.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdio.h>
#include <stdarg.h>

//unix-utils
#include <assert.h>
#include <errno.h>
#include <signal.h>
#include <locale.h>
#include <string.h>
#include <limits.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/stat.h>

//xcb-x11 stuff
#include <xcb/xcb_cursor.h>
#include <X11/keysym.h>
#include <xcb/xcb.h>
#include <xcb/xcb_keysyms.h>
#include <xcb/xcb_icccm.h>
#include <xcb/xcb_atom.h>
#include <xcb/xcb_aux.h>
#include <xcb/xcb_ewmh.h>
#include <xcb/xcb_event.h>
#include <xcb/xcb_util.h>
#include <xcb/randr.h>
#include <X11/Xlib.h>

#ifdef XINERAMA
  #include <X11/extensions/Xinerama.h>
#endif

// WM-NAME so it could be changes later
#define WM_NAME "txwm"

//------------------------------------

// structs and enums

typedef struct Monitor Monitor;
typedef struct Client Client;
typedef struct Node Node;

enum { //cursor modes
  CurNormal,
  CurResize,
  CurMove,
  CurLast
};

enum { // window jump directions
  DIR_LEFT,
  DIR_RIGHT,
  DIR_UP,
  DIR_DOWN
};

enum { // colors
  bor_c,
  fg_c,
  bg_c,
  last_c
};

enum { // window split type*
  SPLIT_NONE,
  SPLIT_H,
  SPLIT_V
};

enum { // WM protocols for icccm and ewmh support
  WMProtocols, 
  WMDelete, 
  WMState,
  WMTakeFocus, 
  WMLast 
};

enum { // arg type for conf
  ARG_NONE,
  ARG_INT,
  ARG_UINT,
  ARG_FLOAT,
  ARG_CMD
};

struct Client { 
  char name[256];
  float mina, maxa;
  float cfact;
  int x, y, w, h;
  int oldx, oldy, oldw, oldh;
  int basew, baseh, incw, inch, maxw, maxh, minw, minh;
  int bw, oldbw;
  uint32_t tags;
  bool isfixed, isfloating, attachaside, isurgent, neverfocus, oldstate, isfullscreen;
  Client *next;
  Client *snext;
  Monitor *mon;
  xcb_window_t win;
  bool isscratchpad;
};

struct Node { // a window in arrangement
  int split;
  double ratio;
  Client *client;
  Node *first;
  Node *second;
  Node *parent;
};

typedef struct {
  const char *symbol;
  void (*arrange)(Monitor *);
} Layout;

typedef struct { // custom rules(settings) for special wins
  char *class;
  uint32_t tags;
  bool isfloating;
} Rule;

typedef struct { // window tags
  const char *name;
  const Layout *layout;
  float mfact;
  int nmaster;
} Tag;

struct Monitor {
  char ltsymbol[16];
  int num;
  int mx, my, mw, mh;
  int wx, wy, ww, wh;
  int *nmasters;
  double *mfacts;
  uint32_t seltags, sellt, curtag, prevtag;
  uint32_t tagset[2];
  Client *clients;
  Client *sel;
  Client *stack;
  Monitor *next;
  const Layout *lt[2];
  const Layout **lts;
  
  int next_split;
  Node **trees;
};

typedef union { 
  int i;
  uint32_t ui;
  float f;
  const void *v;
} Arg;

typedef struct {
  uint16_t mod;
  xcb_keysym_t keysym;
  void (*func)(const Arg *);
  Arg arg;
} Key;

typedef struct {
  uint16_t mask;
  uint8_t button;
  void (*func)(const Arg *);
  const Arg arg;
} Button;

typedef struct { // defined actions for conf
  const char *name;
  void (*func)(const Arg *);
  int arg_type;
  int default_int;
} ActionMap;

//------------------------------------
// vars
//------------------------------------

static Monitor *mons = NULL, *selmon = NULL; // monitor; selected monitor
static int screen; // screen number, not screen
static xcb_connection_t *conn = NULL;
static xcb_window_t root;
static xcb_screen_t *xscreen; // actual screen
static xcb_generic_error_t *err = NULL;
static int sw, sh;
static uint32_t numlockmask = 0;
static xcb_ewmh_connection_t ewmh;
static xcb_window_t wm_check_win;
static volatile sig_atomic_t running = 1;
static xcb_cursor_t cursor[CurLast]; //default cursor
static xcb_key_symbols_t *syms = NULL;

static xcb_atom_t wmatom[WMLast];

static int randr_base = 0;

//------------------------------------
// defines
//------------------------------------


static void notify(const char *urgency, const char *summary, const char *body);

static void _testErr(const char* file, const int line) {
  if (err) {
    char buf[256];
    snprintf(buf, sizeof(buf), "%s:%d / req returned err %i, \"%s\"\n", file, line,
      (int)err->error_code, xcb_event_get_error_label(err->error_code));
    
    notify("normal", "XCB Error", buf);  
  
    free(err);
    err = NULL;
  }
}

#define testErr() _testErr(__FILE__, __LINE__);
#define LENGTH(X) (sizeof X / sizeof X[0])
#define MIN(A, B) ((A) < (B) ? (A) : (B))
#define MAX(A, B) ((A) > (B) ? (A) : (B))
#define ISVISIBLE(C) ((C->tags & C->mon->tagset[C->mon->seltags]))

//------------------------------------
// func declaration
//------------------------------------
static void checkotherwm(void);
static void die(const char *errstr, ...);
static void setup(void);
static void sigchld(int i);
static bool updategeom(void);
static void updatebarpos(Monitor *m);
static Monitor *createmon(void);
static void detach(Client *c);
static void s_ewmh(void);
static void s_cursor(void);
static void detachstack(Client *c);
static void attach(Client *c);
static void attachstack(Client *c);
static void cleanupmon(Monitor *mon);
static void update_ewmh_desktop(void);
static void clean_cursor(void);
static void g_keys(void);
static void setclientstate(Client *c, long state);
static void updatenumlockmask(void);
static void monocle(Monitor *m);
static void togglemonocle(const Arg *arg);
static void viewprev(const Arg *arg);
static void scratchpad_move(const Arg *arg);
static void scratchpad_toggle(const Arg *arg);
static void update_struts(xcb_window_t win);
static Client *wintoclient(xcb_window_t w);
static Monitor *wintomon(xcb_window_t w);
static void tag(const Arg *arg);
static void manage(xcb_window_t w, xcb_get_window_attributes_reply_t *wa);
static void unmanage(Client *c, bool destroyed);
static void resize(Client *c, int x, int y, int w, int h);
static void arrange(Monitor *m);
static void focus(Client *c);
static void spawn(const Arg *arg);
static void view(const Arg *arg);
static void killclient(const Arg *arg);
static void scan(void);
static void run(void);
static void cleanup(void);
static bool isdock(xcb_window_t w);
static void maprequest(xcb_generic_event_t *ev);
static void destroynotify(xcb_generic_event_t *ev);
static void enternotify(xcb_generic_event_t *ev);
static void keypress(xcb_generic_event_t *ev);
static Node *create_leaf(Client *c);
static Node *find_leaf(Node *n, Client *c);
static void insert_node(Monitor *m, Client *c);
static void remove_node(Monitor *m, Client *c);
static void arrange_tree(Node *n, int x, int y, int w, int h);
static void setsplit(const Arg *arg);
static void resizesplit(const Arg *arg);
static bool is_in_dir(int dir, int cur_cx, int cur_cy, int cand_cx, int cand_cy);
static void focusdir(const Arg *arg);
static void warp_pointer(Client *c);
static xcb_atom_t getatom(const char *name);
static bool sendevent(xcb_window_t w, xcb_atom_t proto,
           int mask, long d0, long d1, long d2, long d3, long d4);
static void setclientstate(Client *c, long state);
static void updatesizehints(Client *c);
static void updatewmhints(Client *c);
static void updatetitle(Client *c);
static void seturgent(Client *c, bool urg);
static void unmapnotify(xcb_generic_event_t *ev);
static void propertynotify(xcb_generic_event_t *ev);
static void applysizehints(Client *c, int *x, int *y, int *w, int *h);
static void unfocus(Client *c);
static bool should_float(xcb_window_t w);
static void configrequest(xcb_generic_event_t *ev);
static void togglefloating(const Arg *arg);
static bool send_wm_delete(xcb_window_t w);
static void setfullscreen(Client *c, bool fullscreen);
static void togglefullscreen(const Arg *arg);
static void clientmessage(xcb_generic_event_t *ev);
static Client *find_neighbour_in_dir(Client *cur, int dir);
static void swapdir(const Arg *arg);
static void quit(const Arg *arg);
static void movemouse(const Arg *arg);
static void resizemouse(const Arg *arg);
static Monitor *dirtomon(int dir);
static void focusmon(const Arg *arg);
static void tagmon(const Arg *arg);
static void update_client_list(void);
static void buttonpress(xcb_generic_event_t *ev);
static void grabbuttons(Client *c);
static bool bind_from_map(uint16_t mod, xcb_keysym_t sym,
                           const char *action, const char *arg_str);
static xcb_keysym_t parse_keycombo(char *combo, uint16_t *out_mod);
static void reload_config(const Arg *arg);
static void default_config(const char *path);

//------------------------------------
// config vars
//------------------------------------

static unsigned int borderpx     = 2;
static uint32_t normbordercolor  = 0x444444; //grey
static uint32_t selbordercolor   = 0x005577; //ligth blue
static float mfact               = 0.55;     //master window tile factor
static int nmaster               = 1;
static char cursor_theme[128] = "";
static int cursor_size = 24;
static bool first_boot = true;
static uint16_t gappx = 0; // gap between wins

static Layout layouts[] = {
  { "[]=", NULL },
  { "[M]", monocle },
};

static Tag tags[] = { // workspace names
  { "1", &layouts[0], -1, -1 },
  { "2", &layouts[0], -1, -1 },
  { "3", &layouts[0], -1, -1 },
  { "4", &layouts[0], -1, -1 },
  { "5", &layouts[0], -1, -1 },
};

static const Button buttons[] = { // special key binds
  { XCB_MOD_MASK_4, XCB_BUTTON_INDEX_1, movemouse,   {0} },
  { XCB_MOD_MASK_4, XCB_BUTTON_INDEX_3, resizemouse, {0} },
};
static const ActionMap action_map[] = { // all commands for conf
  { "exec",            spawn,            ARG_CMD,   0 },
  { "kill",            killclient,       ARG_NONE,  0 },
  { "reload",          reload_config,    ARG_NONE,  0 },
  { "quit",            quit,             ARG_NONE,  0 },
  { "floating_toggle", togglefloating,   ARG_NONE,  0 },
  { "fullscreen",      togglefullscreen, ARG_NONE,  0 },
  { "split_h",         setsplit,         ARG_INT,   SPLIT_H },
  { "split_v",         setsplit,         ARG_INT,   SPLIT_V },
  { "focus_left",      focusdir,         ARG_INT,   DIR_LEFT },
  { "focus_right",     focusdir,         ARG_INT,   DIR_RIGHT },
  { "focus_up",        focusdir,         ARG_INT,   DIR_UP },
  { "focus_down",      focusdir,         ARG_INT,   DIR_DOWN },
  { "focus_mon_next",  focusmon,         ARG_INT,  1 },
  { "focus_mon_prev",  focusmon,         ARG_INT, -1 },
  { "tag_mon_next",    tagmon,           ARG_INT,  1 },
  { "tag_mon_prev",    tagmon,           ARG_INT, -1 },
  { "swap_left",       swapdir,          ARG_INT,   DIR_LEFT },
  { "swap_right",      swapdir,          ARG_INT,   DIR_RIGHT },
  { "swap_down",       swapdir,          ARG_INT,   DIR_DOWN },
  { "swap_up",         swapdir,          ARG_INT,   DIR_UP },
  { "view",            view,             ARG_UINT,  0 },
  { "tag",             tag,              ARG_UINT,  0 },
  { "resize_split",    resizesplit,      ARG_FLOAT, 0 },
  { "monocle",           togglemonocle,     ARG_NONE,  0 },
  { "view_prev",         viewprev,          ARG_NONE,  0 },
  { "scratchpad_move",   scratchpad_move,   ARG_NONE,  0 },
  { "scratchpad_toggle", scratchpad_toggle, ARG_NONE,  0 },

};


static Key *dyn_keys = NULL; // keybinds
static size_t num_keys = 0;  

static Rule *dyn_rules = NULL; //special win rules
static size_t num_rules = 0;

//------------------------------------

//funcs for config
static void load_config(void);
static void add_rule(const char *class_name, bool isfloating, uint32_t tags);
static void free_rules(void);

#define TAGMASK ((1 << LENGTH(tags)) - 1)

//------------------------------------
// funcs
//------------------------------------

// main setup func
void setup(void) {
  sigchld(0);
  
  sw = xscreen->width_in_pixels;
  sh = xscreen->height_in_pixels;
  
  syms = xcb_key_symbols_alloc(conn);

  updategeom();
  
  load_config();

  const xcb_query_extension_reply_t *ext = xcb_get_extension_data(conn, &xcb_randr_id);
  if (ext && ext->present) randr_base = ext->first_event;
  
  xcb_randr_select_input(conn, root, XCB_RANDR_NOTIFY_MASK_SCREEN_CHANGE);

  s_ewmh();
  s_cursor();

  uint32_t mask = XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT |
                    XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY |
                    XCB_EVENT_MASK_PROPERTY_CHANGE |
                    XCB_EVENT_MASK_ENTER_WINDOW |
                    XCB_EVENT_MASK_POINTER_MOTION;

  xcb_change_window_attributes(conn, root, XCB_CW_EVENT_MASK, &mask);

  g_keys();
  xcb_flush(conn);
}

// sets default config if file doesnt exist
static void default_config(const char *path) {
  char dir[PATH_MAX];
  const char *home = getenv("HOME");
  if (!home) return;

  snprintf(dir, sizeof(dir), "%s/.config", home);
  mkdir(dir, 0755);
  snprintf(dir, sizeof(dir), "%s/.config/txwm", home);
  mkdir(dir, 0755);

  FILE *fp = fopen(path, "w");
  if (!fp) die("FATAL: fp failed @default_config\n");

  fputs(
    "# txwm default configuration\n\n"
    "set border_width 2\n"
    "set border_focus 0x005577\n"
    "set border_normal 0x444444\n\n"
    "# Core keybindings\n"
    "bindsym Mod4+Return exec alacritty\n"
    "bindsym Mod4+d exec rofi -show drun\n"
    "bindsym Mod4+Shift+q kill\n"
    "bindsym Mod4+Shift+c reload\n"
    "bindsym Mod4+Shift+e quit\n\n"
    "# Window management\n"
    "bindsym Mod4+f fullscreen\n"
    "bindsym Mod4+Shift+m monocle\n"
    "bindsym Mod4+p view_prev\n"
    "bindsym Mod4+s scratchpad_move\n"
    "bindsym Mod4+Shift+d scratchpad_toggle\n"
    "bindsym Mod4+Shift+space floating_toggle\n"
    "bindsym Mod4+h split_h\n"
    "bindsym Mod4+v split_v\n\n"
    "# Focus & movement\n"
    "bindsym Mod4+Left focus_left\n"
    "bindsym Mod4+Right focus_right\n"
    "bindsym Mod4+Up focus_up\n"
    "bindsym Mod4+Down focus_down\n"
    "bindsym Mod4+Shift+Left swap_left\n"
    "bindsym Mod4+Shift+Right swap_right\n\n"
    "# Workspaces (tags)\n"
    "bindsym Mod4+1 view 1\n"
    "bindsym Mod4+2 view 2\n"
    "bindsym Mod4+3 view 3\n"
    "bindsym Mod4+4 view 4\n"
    "bindsym Mod4+5 view 5\n"
    "bindsym Mod4+Shift+1 tag 1\n"
    "bindsym Mod4+Shift+2 tag 2\n"
    "bindsym Mod4+Shift+3 tag 3\n"
    "bindsym Mod4+Shift+4 tag 4\n"
    "bindsym Mod4+Shift+5 tag 5\n\n"
    "# Rules\n\n"
    "rule Pavucontrol floating\n",
    fp
  );

  fclose(fp);
  notify("normal", WM_NAME, "Created default config inside .config/txwm");
}


// adds rules
static void add_rule(const char *class_name, bool isfloating, uint32_t tags) {
  dyn_rules = realloc(dyn_rules, sizeof(Rule) * (num_rules + 1));
  if (!dyn_rules) die("fatal: realloc failed @rules\n");
  dyn_rules[num_rules++] = (Rule) {
    .class = strdup(class_name),
    .tags = tags,
    .isfloating = isfloating
  };
}

// frees rules
static void free_rules(void) {
  for (size_t i = 0; i < num_rules; i ++) {
    free(dyn_rules[i].class);
  }
  free(dyn_rules);
  dyn_rules = NULL;
  num_rules = 0;
}

//sets key combos for conf
static xcb_keysym_t parse_keycombo(char *combo, uint16_t *out_mod) {
  *out_mod = 0;
  xcb_keysym_t sym = XCB_NO_SYMBOL;
  
  for (char *tok = strtok(combo, "+"); tok; tok = strtok(NULL, "+")) {

    if (strcmp(tok, "Mod4") == 0 || strcmp(tok, "Super") == 0) 
      *out_mod |= XCB_MOD_MASK_4;

    else if (strcmp(tok, "Mod1") == 0 || strcmp(tok, "Alt") == 0)
      *out_mod |= XCB_MOD_MASK_1;

    else if (strcmp(tok, "Shift") == 0) 
      *out_mod |= XCB_MOD_MASK_SHIFT;
    
    else if (strcmp(tok, "Control") == 0 || strcmp(tok, "Ctrl") == 0)
      *out_mod |= XCB_MOD_MASK_CONTROL;
    
    else sym = XStringToKeysym(tok);
  }
  return sym;
}


// adds keybind
static void 
add_keybind(uint16_t mod, xcb_keysym_t sym, void(*func)(const Arg *), Arg arg) {
  dyn_keys = realloc(dyn_keys, sizeof(Key) * (num_keys + 1));
  if (!dyn_keys) die("fatal error: realloc failed\n");
  dyn_keys[num_keys++] = (Key){
    .mod = mod,
    .keysym = sym,
    .func = func,
    .arg = arg
  };                            
}

// frees keybind
static void free_keys(void) {
  for (size_t i = 0; i < num_keys; i++) {
    if (dyn_keys[i].func == spawn && dyn_keys[i].arg.v) {
      char **argv = (char **)dyn_keys[i].arg.v;
      for (int j = 0; argv[j]; j++) free(argv[j]);
      free(argv);
    }
  }
  free(dyn_keys);
  dyn_keys = NULL;
  num_keys = 0;
}


// special data for bars
static void update_client_list(void) {
  xcb_window_t wins[256];
  xcb_window_t stack[256];

  uint32_t count = 0;
  uint32_t scount = 0;

  for (Monitor *m = mons; m; m = m->next) {
    for (Client *c = m->clients; c && count < 256; c = c->next) {
      wins[count++] = c->win;
    }
    for (Client *c = m->stack; c && scount < 256; c = c->snext) {
      stack[scount++] = c->win;
    }
  }
  xcb_ewmh_set_client_list(&ewmh, screen, count, wins);
  xcb_ewmh_set_client_list_stacking(&ewmh, screen, scount, stack);
}


// CONFIG SECTION ------

// loads config from the file
static void load_config(void) {
  free_keys();
  free_rules();

  char path[PATH_MAX];
  const char *home = getenv("HOME");
  if (!home) {
    die("FATAL ERROR: config failed, idk");
    return;
  }

  snprintf(path, sizeof(path), "%s/.config/txwm/config", home);

  FILE *fp = fopen(path, "r");
  if (!fp) {
    default_config(path);
    fp = fopen(path, "r");    

    if (!fp) die("FATAL: fp failed @load_config()\n");
  }

  char line[512];
  int line_num = 0;

  // the main loop, setting properties based on conf
  while (fgets(line, sizeof(line), fp)) {
    line_num++;

    // fluff to set syntax
    line[strcspn(line, "\r\n")] = 0;
    char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '#' || *p == '\0') continue;

    char *cmd = strtok(p, " \t");
    if (!cmd) continue;

    // set keyword: sets vars
    if (strcmp(cmd, "set") == 0) {
      char *key = strtok(NULL, " \t");
      char *val = strtok(NULL, " \t");
      if (!key || !val) continue;

      if (strcmp(key, "border_width") == 0) borderpx = atoi(val);
      else if (strcmp(key, "border_normal") ==0) normbordercolor = strtoul(val, NULL, 16);
      else if (strcmp(key, "gap") == 0) gappx = atoi(val);
      else if (strcmp(key, "border_focus") ==0) selbordercolor = strtoul(val, NULL, 16);
      else if (strcmp(key, "cursor_size") ==0) cursor_size = atoi(val);
      else if (strcmp(key, "cursor_theme") ==0) {
        strncpy(cursor_theme, val, sizeof(cursor_theme) - 1);
        cursor_theme[sizeof(cursor_theme) - 1] = '\0';
      }
    }

    //bindsym keyword: sets keybind
    else if (strcmp(cmd, "bindsym") == 0) {
      char *combo = strtok(NULL, " \t");
      char *action = strtok(NULL, " \t");
      char *arg = strtok(NULL, "");

      if (!combo || !action) continue;

      if (arg) {
        arg += strspn(arg, " \t");
        if (*arg == '\0') arg = NULL;
      }

      uint16_t mod = 0;
      xcb_keysym_t sym = parse_keycombo(combo, &mod);

      if (sym == XCB_NO_SYMBOL || !bind_from_map(mod, sym, action, arg)) {
        char buf[128];
        snprintf(buf, sizeof(buf), "Line %d, invalid kb %s", line_num, action);
        notify("normal", "Config Warning", buf);
      }
    }

    // rule keyword: sets rules for wins
    else if (strcmp(cmd, "rule") == 0) {
      char *cls = strtok(NULL, " \t");
      char *mode = strtok(NULL, " \t");
      char *tstr = strtok(NULL, " \t");
      if (!cls || !mode) continue;

      bool flt = (strcmp(mode, "floating") == 0);
      uint32_t tag_mask = 0;
      if (tstr) {
        int t = atoi(tstr);
        if (t >= 1 && t <= (int)LENGTH(tags)) tag_mask = 1 << (t - 1);
      }
      add_rule(cls, flt, tag_mask);
    }
      
    // exec keyword: execs
    else if (strcmp(cmd, "exec") == 0 && first_boot) {
      char *sh_cmd = strtok(NULL, "");
      if (sh_cmd) {
        sh_cmd += strspn(sh_cmd, " \t");
        if (*sh_cmd != '\0') {
          char *argv[] = { "/bin/sh", "-c", sh_cmd, NULL };
          spawn(&(Arg){ .v = argv });
        }
      }
    }

  }

  fclose(fp); // closes file

  first_boot = false; // saves the open apps, so reload works

  if (num_keys == 0) { // config blank
    die("config failed FATAL ERROR");
  }
}

// reloads the config
static void reload_config(const Arg *arg) {
  (void)arg;
  load_config();
  g_keys();
  for (Monitor *m = mons; m; m = m->next) {
    for (Client *c = m->clients; c; c = c->next) {
      c->bw = c->isfullscreen ? 0 : borderpx;
      uint32_t col = (c == m->sel) ? selbordercolor : normbordercolor;
      xcb_change_window_attributes(conn, c->win, XCB_CW_BORDER_PIXEL, &col);
    }
    arrange(m);
  }
  notify("normal", WM_NAME, "Config reload");
}

void monocle(Monitor *m) {
  for (Client *c = m->clients; c; c = c->next) {
    if (!ISVISIBLE(c) || c->isfloating) continue;
    int gw = m->ww - (2 * c->bw) - (2 * gappx);
    int gh = m->wh - (2 * c->bw) - (2 * gappx);
    resize(c, m->wx + gappx, m->wy + gappx, MAX(50, gw), MAX(50, gh));
  }
  if (m->sel && ISVISIBLE(m->sel) && !m->sel->isfloating) {
    uint32_t top = XCB_STACK_MODE_ABOVE;
    xcb_configure_window(conn, m->sel->win, XCB_CONFIG_WINDOW_STACK_MODE, &top);
  }
}

void togglemonocle(const Arg *arg) {
  (void)arg;
  selmon->sellt ^= 1;
  selmon->lt[selmon->sellt] = (selmon->lt[selmon->sellt ^ 1] == &layouts[0]) ?
                              &layouts[1] : &layouts[0];
  selmon->lts[selmon->curtag] = selmon->lt[selmon->sellt];
  strncpy(selmon->ltsymbol, selmon->lt[selmon->sellt]->symbol, sizeof(selmon->ltsymbol));
  arrange(selmon);
}

//------------------------------------

// MULTI MONITOR SECTION

// sets motitor's direction
static Monitor *dirtomon(int dir) {
  Monitor *m = NULL;
  if (dir > 0) {
    if (!(m = selmon->next)) m = mons;
  } else if (selmon == mons) {
    for (m = mons; m->next; m = m->next);
  } else {
    for (m = mons; m->next != selmon; m = m->next);
  }
  return m;
}

// focuses a selected monitor
static void focusmon(const Arg *arg) {
  if (!mons->next) return;
  Monitor *m = dirtomon(arg->i);
  if (m == selmon) return;
  unfocus(selmon->sel);
  selmon = m;
  focus(NULL);
  if (selmon->sel) warp_pointer(selmon->sel);
}

// tags a monitor as the one used
static void tagmon(const Arg *arg) {
  if (!selmon->sel || !mons->next) return;
  Monitor *m = dirtomon(arg->i);
  if (m == selmon) return;

  Client *c = selmon->sel;
  if (!c->isfloating) remove_node(selmon, c);
  detach(c);
  detachstack(c);

  c->mon = m;
  c->tags = m->tagset[m->seltags];
  attach(c);
  attachstack(c);
  if (!c->isfloating) insert_node(m, c);

  focus(NULL);
  arrange(selmon);
  arrange(m);
}

//------------------------------------

// applies special rules to windows
static void apply_rules(Client *c) {
  xcb_icccm_get_wm_class_reply_t ch;
  if (!xcb_icccm_get_wm_class_reply(conn, xcb_icccm_get_wm_class(conn, c->win), &ch, NULL))
    return;

  for (size_t i = 0; i < num_rules; i++) {
    if (ch.class_name && strstr(ch.class_name, dyn_rules[i].class)) {
      c->isfloating = dyn_rules[i].isfloating;
      if (dyn_rules[i].tags & TAGMASK) c->tags = dyn_rules[i].tags;
    }
  }
  xcb_icccm_get_wm_class_reply_wipe(&ch);
}

// sets ARG type for conf
static bool 
bind_from_map(uint16_t mod, xcb_keysym_t sym, const char *action, const char *arg_str) {
  for (size_t i = 0; i < LENGTH(action_map); i++) {
    if (strcmp(action, action_map[i].name) != 0) continue;

    Arg a = {0};
    
    switch (action_map[i].arg_type) {
      case ARG_NONE: break;
      case ARG_INT: a.i = arg_str ? atoi(arg_str) : action_map[i].default_int; break;
      case ARG_UINT: if (!arg_str) return false;
                     a.ui = 1 << (atoi(arg_str) -1);
                     break;
      case ARG_FLOAT: if (!arg_str) return false;
                      a.f = strtof(arg_str, NULL);
                      break;
      case ARG_CMD: {
        if (!arg_str) return false;
        char **argv = malloc(sizeof(char *) * 4);
        argv[0] = strdup("/bin/sh");
        argv[1] = strdup("-c");
        argv[2] = strdup(arg_str);
        argv[3] = NULL;
        a.v = argv;
        break;
      }
    }

    add_keybind(mod, sym, action_map[i].func, a);
    return true;
  }

  return false;
}

// finds a specific atom by name
xcb_atom_t getatom(const char *name) {
  xcb_intern_atom_reply_t *r = 
    xcb_intern_atom_reply(conn, xcb_intern_atom(conn, 0, strlen(name), name), NULL);
  
  xcb_atom_t result = r ? r->atom : XCB_ATOM_NONE;

  return result;
}

// sends an event to a window
bool sendevent(xcb_window_t w, xcb_atom_t proto, int mask, 
               long d0, long d1, long d2, long d3, long d4) {

  int n;
  xcb_atom_t *protocols;
  bool exists = false;
  xcb_icccm_get_wm_protocols_reply_t reply;

  if (proto == wmatom[WMTakeFocus] || proto == wmatom[WMDelete]) {
    if (xcb_icccm_get_wm_protocols_reply(conn, 
      xcb_icccm_get_wm_protocols(conn, w, wmatom[WMProtocols]), &reply, NULL)) {
      protocols = reply.atoms;
      n = reply.atoms_len;
      while (!exists && n--) exists = protocols[n] == proto;

      xcb_icccm_get_wm_protocols_reply_wipe(&reply);
    } 
  }
  else {
    exists = true;
  }

  if (exists) {
    xcb_client_message_event_t ev = {
      .response_type = XCB_CLIENT_MESSAGE,
      .format = 32,
      .window = w,
      .type = (proto == wmatom[WMTakeFocus] || proto == wmatom[WMDelete]) ?
                wmatom[WMProtocols] : proto,
      .data.data32 = { 
        (uint32_t)d0, (uint32_t)d1, (uint32_t)d2, (uint32_t)d3, (uint32_t)d4 
      }
    };
    xcb_send_event(conn, 0, w, mask, (char *)&ev);
    xcb_flush(conn);
  }
  return exists;
}

// sets the client state
void setclientstate(Client *c, long state) {
  uint32_t data[] = { (uint32_t)state, XCB_NONE };
  xcb_change_property(conn, XCB_PROP_MODE_REPLACE, c->win,
                     wmatom[WMState], wmatom[WMState], 32, 2, data);
}

// updates according to size hints
void updatesizehints(Client *c) {
  xcb_size_hints_t hints;
  if (!xcb_icccm_get_wm_normal_hints_reply(conn, 
      xcb_icccm_get_wm_normal_hints(conn, c->win), &hints, NULL)) return;

  if (hints.flags & XCB_ICCCM_SIZE_HINT_BASE_SIZE) {
    c->basew = hints.base_width;
    c->baseh = hints.base_height;
  } else if (hints.flags & XCB_ICCCM_SIZE_HINT_P_MIN_SIZE) {
    c->basew = hints.min_width;
    c->baseh = hints.min_height;
  } else {
    c->basew = c->baseh = 0;
  }

  if (hints.flags & XCB_ICCCM_SIZE_HINT_P_RESIZE_INC) {
    c->incw = hints.width_inc;
    c->inch = hints.height_inc;
  } else {
    c->incw = c->inch = 0;
  }

  if (hints.flags & XCB_ICCCM_SIZE_HINT_P_MAX_SIZE) {
    c->maxw = hints.max_width;
    c->maxh = hints.max_height;
  } else {
    c->maxw = c->maxh = 0;
  }

  if (hints.flags & XCB_ICCCM_SIZE_HINT_P_MIN_SIZE) {
    c->minw = hints.min_width;
    c->minh = hints.min_height;
  } else if (hints.flags & XCB_ICCCM_SIZE_HINT_BASE_SIZE) {
    c->minw = hints.base_width;
    c->minh = hints.base_height;
  } else {
    c->minw = c->minh = 0;
  }

  if (hints.flags & XCB_ICCCM_SIZE_HINT_P_ASPECT) {
    c->mina = (float)hints.min_aspect_den / hints.min_aspect_num;
    c->maxa = (float)hints.max_aspect_num / hints.max_aspect_den;
  } else {
    c->maxa = c->mina = 0.0;
  }

  c->isfixed = (c->maxw && c->maxh && c->maxw == c->minw && c->maxh == c->minh);
  if (c->isfixed) c->isfloating = true;
}

// applies the size accoriding to the hints
void applysizehints(Client *c, int *x, int *y, int *w, int *h) {
  (void)x;
  (void)y;

  bool baseismin = (c->basew == c->minw && c->baseh == c->minh);
  if (!baseismin) {
    *w -= c->basew;
    *h -= c->baseh;
  }
  if (c->mina > 0 && c->maxa > 0) {
    if (c->maxa < (float)*w / *h)
      *w = *h * c->maxa + 0.5;
    else if (c->mina < (float)*h / *w)
      *h = *w * c->mina + 0.5;
  }
  if (baseismin) {
    *w -= c->basew;
    *h -= c->baseh;
  }
  if (c->incw) *w -= *w % c->incw;
  if (c->inch) *h -= *h % c->inch;

  *w = MAX(*w + c->basew, c->minw);
  *h = MAX(*h + c->baseh, c->minh);
  if (c->maxw) *w = MIN(*w, c->maxw);
  if (c->maxh) *h = MIN(*h, c->maxh);
}

// sets the mode of a window to urgent
void seturgent(Client *c, bool urg) {
  c->isurgent = urg;
  xcb_icccm_wm_hints_t wmh;
  if (xcb_icccm_get_wm_hints_reply(conn, xcb_icccm_get_wm_hints(conn, c->win), 
      &wmh, NULL)) {
    if (urg)
      wmh.flags |= XCB_ICCCM_WM_HINT_X_URGENCY;
    else
      wmh.flags &= ~XCB_ICCCM_WM_HINT_X_URGENCY;
    xcb_icccm_set_wm_hints(conn, c->win, &wmh);
  }

  if (urg) {
    xcb_ewmh_set_wm_state(&ewmh, c->win, 1, &ewmh._NET_WM_STATE_DEMANDS_ATTENTION);
  } else if (!c->isfullscreen) {
    xcb_ewmh_set_wm_state(&ewmh, c->win, 0, NULL);
  }
}

// updates wm hints
static void updatewmhints(Client *c) {
  xcb_icccm_wm_hints_t wmh;
  if (!xcb_icccm_get_wm_hints_reply(conn,
      xcb_icccm_get_wm_hints(conn, c->win), &wmh, NULL)) {
    return;
  }

  if (c == selmon->sel && (wmh.flags & XCB_ICCCM_WM_HINT_X_URGENCY)) {
    wmh.flags &= ~XCB_ICCCM_WM_HINT_X_URGENCY;
    xcb_icccm_set_wm_hints(conn, c->win, &wmh);
  } else {
    c->isurgent = (wmh.flags & XCB_ICCCM_WM_HINT_X_URGENCY) ? true : false;
  }

  if (wmh.flags & XCB_ICCCM_WM_HINT_INPUT)
    c->neverfocus = !wmh.input;
  else
    c->neverfocus = false;
}

// updates the title (not needed for wm, only for icccm and ewmh)
static void updatetitle(Client *c) {
  xcb_ewmh_get_utf8_strings_reply_t ewmh_name;
  if (xcb_ewmh_get_wm_name_reply(&ewmh,
      xcb_ewmh_get_wm_name(&ewmh, c->win), &ewmh_name, NULL)) {
    size_t len = MIN(sizeof(c->name) - 1, ewmh_name.strings_len);
    memcpy(c->name, ewmh_name.strings, len);
    c->name[len] = '\0';
    xcb_ewmh_get_utf8_strings_reply_wipe(&ewmh_name);
    return;
  }

  xcb_icccm_get_text_property_reply_t icccm_name;
  if (xcb_icccm_get_wm_name_reply(conn,
      xcb_icccm_get_wm_name(conn, c->win), &icccm_name, NULL)) {
    size_t len = MIN(sizeof(c->name) - 1, icccm_name.name_len);
    memcpy(c->name, icccm_name.name, len);
    c->name[len] = '\0';
    xcb_icccm_get_text_property_reply_wipe(&icccm_name);
  }
}


// moves the cursor with the window focus
void movemouse(const Arg *arg) {
  (void)arg;
  Client *c = selmon->sel;
  if (!c || c->isfullscreen) return;
  if (!c->isfloating) togglefloating(NULL);

  xcb_query_pointer_reply_t *p = 
      xcb_query_pointer_reply(conn, xcb_query_pointer(conn, root), NULL);
  if(!p) return;
  int start_x = p->root_x; 
  int start_y = p->root_y;
  
  int orig_x = c->x;
  int orig_y = c->y;

  free(p);

  xcb_grab_pointer_reply_t *grab = xcb_grab_pointer_reply(conn, 
      xcb_grab_pointer(conn, 0, root, XCB_EVENT_MASK_BUTTON_RELEASE |
      XCB_EVENT_MASK_POINTER_MOTION, XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC, XCB_NONE,
      cursor[CurMove], XCB_CURRENT_TIME), NULL);

  if (!grab || grab->status != XCB_GRAB_STATUS_SUCCESS) {
    free(grab);
    return;
  }
  free(grab);

  xcb_generic_event_t *ev;
  while ((ev = xcb_wait_for_event(conn))) {
    uint8_t type = ev->response_type & ~0x80;
    if (type == XCB_MOTION_NOTIFY) {
      xcb_motion_notify_event_t *me = (xcb_motion_notify_event_t *)ev;
      resize(c, orig_x + (me->root_x - start_x), orig_y + (me->root_y - start_y),
             c->w, c->h);

      xcb_flush(conn);
    }
    else if (type == XCB_BUTTON_RELEASE) {
      free(ev);
      break;
    }
    free(ev);
  }
  xcb_ungrab_pointer(conn, XCB_CURRENT_TIME);
  xcb_flush(conn);
}

// changes the mouse cursor
void resizemouse(const Arg *arg) {
  (void)arg;
  Client *c = selmon->sel;
  if (!c || c->isfullscreen) return;
  if (!c->isfloating) togglefloating(NULL);

  int orig_x = c->x, orig_y = c->y;
  xcb_warp_pointer(conn, XCB_NONE, c->win, 0, 0, 0, 0, c->w, c->h);

  xcb_grab_pointer_reply_t *grab = xcb_grab_pointer_reply(conn,
    xcb_grab_pointer(conn, 0, root,
      XCB_EVENT_MASK_BUTTON_RELEASE | XCB_EVENT_MASK_POINTER_MOTION,
      XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC, XCB_NONE, 
        cursor[CurResize], XCB_CURRENT_TIME), NULL);
  if (!grab || grab->status != XCB_GRAB_STATUS_SUCCESS) {
    free(grab);
    return;
  }
  free(grab);

  xcb_generic_event_t *ev;
  while ((ev = xcb_wait_for_event(conn))) {
    uint8_t type = ev->response_type & ~0x80;
    if (type == XCB_MOTION_NOTIFY) {
      xcb_motion_notify_event_t *me = (xcb_motion_notify_event_t *)ev;
      int nw = MAX(50, me->root_x - orig_x);
      int nh = MAX(50, me->root_y - orig_y);
      resize(c, orig_x, orig_y, nw, nh);
      xcb_flush(conn);
    } else if (type == XCB_BUTTON_RELEASE) {
      free(ev);
      break;
    }
    free(ev);
  }
  xcb_ungrab_pointer(conn, XCB_CURRENT_TIME);
  xcb_flush(conn);
}

// sets keyboard grabbing
void grabbuttons(Client *c) {
  uint16_t modifiers[] = { // numlock 
      0, XCB_MOD_MASK_LOCK, numlockmask, numlockmask | XCB_MOD_MASK_LOCK
  };

  xcb_ungrab_button(conn, XCB_BUTTON_INDEX_ANY, c->win, XCB_MOD_MASK_ANY);

  for (uint32_t i = 0; i < LENGTH(buttons); i++) {
    for (uint32_t m = 0; m < LENGTH(modifiers); m++) {
      xcb_grab_button(conn, 0, c->win,
      XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE | 
      XCB_EVENT_MASK_POINTER_MOTION, XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC,
      XCB_NONE, XCB_NONE, buttons[i].button, buttons[i].mask | modifiers[m]);
    }
  }
}

// handles button pressed
void buttonpress(xcb_generic_event_t *ev) {
  xcb_button_press_event_t *e = (xcb_button_press_event_t *)ev;
  Client *c = wintoclient(e->event);
  if (c && c != selmon->sel) focus(c);

  uint16_t clean = e->state & ~(numlockmask | XCB_MOD_MASK_LOCK);
  for (uint32_t i = 0; i < LENGTH(buttons); i++) {
    if (e->detail == buttons[i].button && 
        (buttons[i].mask & ~(numlockmask | XCB_MOD_MASK_LOCK)) == clean && buttons[i].func)
    {
      buttons[i].func(&(buttons[i].arg));
    }
  }
}

// finds the window in a specific direction for focus switching
Client *find_neighbour_in_dir(Client *cur, int dir) {
  if (!cur) return NULL;

  int cur_cx = cur->x + cur->w / 2;
  int cur_cy = cur->y + cur->h / 2;
  Client *best = NULL;
  long best_score = LONG_MAX;

  for (Client *c = selmon->clients; c; c = c->next) {
    if (c == cur || !ISVISIBLE(c)) continue;

    int cand_cx = c->x + c->w / 2;
    int cand_cy = c->y + c->h / 2;
    if (!is_in_dir(dir, cur_cx, cur_cy, cand_cx, cand_cy)) continue;

    long dx = abs(cand_cx - cur_cx);
    long dy = abs(cand_cy - cur_cy);
    long score = (dir == DIR_LEFT || dir == DIR_RIGHT) ? (dx +dy * 4) : (dy + dx * 4);

    if (score < best_score) {
      best_score = score;
      best = c;
    }
  }
  return best;
}

// focuses the window in a specific direction
void focusdir(const Arg *arg) {
  Client *best = find_neighbour_in_dir(selmon->sel, arg->i);
  if (best) {
    focus(best);
    warp_pointer(best);
  }
}

// swaps 2 wins in a relative direction
void swapdir(const Arg *arg) {
  Client *cur = selmon->sel;
  if (!cur || cur->isfloating) return;

  Client *target = find_neighbour_in_dir(cur, arg->i);
  if (!target || target->isfloating) return;

  Node *n1 = find_leaf(selmon->trees[selmon->curtag], cur);
  Node *n2 = find_leaf(selmon->trees[selmon->curtag], target);
  if (!n1 || !n2) return;

  n1->client = target;
  n2->client = cur;

  arrange(selmon);
  warp_pointer(cur);
}

// gracefully quits the wm
void quit(const Arg *arg) {
  (void)arg;
  running = 0;
}

// gracefully deletes an app window
bool send_wm_delete(xcb_window_t w) {
  return sendevent(w, wmatom[WMDelete], XCB_EVENT_MASK_NO_EVENT, wmatom[WMDelete],
                   XCB_CURRENT_TIME, 0, 0, 0);
}

// fullscreen support
void setfullscreen(Client *c, bool fullscreen) {
  if (fullscreen == c->isfullscreen) return;

  c->isfullscreen = fullscreen;
  if (fullscreen) {
    xcb_ewmh_set_wm_state(&ewmh, c->win, 1, &ewmh._NET_WM_STATE_FULLSCREEN);
    c->oldstate = c->isfloating;
    c->oldbw = c->bw;
    c->oldx = c->x;
    c->oldy = c->y; 
    c->oldw = c->w;
    c->oldh = c->h;
    c->bw = 0;
    c->isfloating = true;
    resize(c, c->mon->mx, c->mon->my, c->mon->mw, c->mon->mh);
    uint32_t top = XCB_STACK_MODE_ABOVE;
    xcb_configure_window(conn, c->win, XCB_CONFIG_WINDOW_STACK_MODE, &top);
  }

  else {
    xcb_ewmh_set_wm_state(&ewmh, c->win, 0, NULL);
    c->isfloating = c->oldstate;
    c->bw = c->oldbw;
    if (c->isfloating) {
      resize(c, c->oldx, c->oldy, c->oldw, c->oldh);
    }
    arrange(c->mon);
  }
  xcb_flush(conn);
}

// toggles between fullscreen
void togglefullscreen(const Arg *arg) {
  (void)arg;
  if (selmon->sel) {
    setfullscreen(selmon->sel, !selmon->sel->isfullscreen);
  }
}

// like a api for bars
void clientmessage(xcb_generic_event_t *ev) {
  xcb_client_message_event_t *e = (xcb_client_message_event_t *)ev;

  if (e->window == root && e->type == ewmh._NET_CURRENT_DESKTOP) {
    uint32_t desktop = e->data.data32[0];
    if (desktop < LENGTH(tags)) {
      Arg a = { .ui = 1 << desktop };
      view(&a);
    }
    return;
  }

  Client *c = wintoclient(e->window);
  if (!c) return;

  if (e->type == ewmh._NET_WM_STATE) {
    if (e->data.data32[1] == ewmh._NET_WM_STATE_FULLSCREEN ||
        e->data.data32[2] == ewmh._NET_WM_STATE_FULLSCREEN) {
      bool fs = (e->data.data32[0] == 1 || (e->data.data32[0] == 2 && !c->isfullscreen));
      setfullscreen(c, fs);
    }
    else if (e->data.data32[1] == ewmh._NET_WM_STATE_DEMANDS_ATTENTION ||
               e->data.data32[2] == ewmh._NET_WM_STATE_DEMANDS_ATTENTION) {
      bool urg = (e->data.data32[0] == 1 ||
                 (e->data.data32[0] == 2 && !c->isurgent));
      if (c != selmon->sel) seturgent(c, urg);
    }
  } else if (e->type == ewmh._NET_ACTIVE_WINDOW) {
    if (c != selmon->sel && !c->isurgent) {
      if (c->mon != selmon) {
        unfocus(selmon->sel);
        selmon = c->mon;
      }
      if (!ISVISIBLE(c)) {
        Arg a = { .ui = c->tags };
        view(&a);
      }
      focus(c);
      arrange(selmon);
    }
  } else if (e->type == ewmh._NET_CLOSE_WINDOW) {
    send_wm_delete(c->win);
  } else if (e->type == ewmh._NET_WM_DESKTOP) {
    uint32_t desktop = e->data.data32[0];
    if (desktop < LENGTH(tags)) {
      if (!c->isfloating) remove_node(c->mon, c);
      c->tags = 1 << desktop;
      xcb_ewmh_set_wm_desktop(&ewmh, c->win, desktop);
      if (!c->isfloating) {
        uint32_t old = c->mon->curtag;
        c->mon->curtag = desktop + 1;
        insert_node(c->mon, c);
        c->mon->curtag = old;
      }
      focus(NULL);
      arrange(c->mon);
    }
  } else if (e->type == ewmh._NET_WM_MOVERESIZE) {
    if (c != selmon->sel) focus(c);
    uint32_t dir = e->data.data32[2];
    if (dir == XCB_EWMH_WM_MOVERESIZE_MOVE)
      movemouse(NULL);
    else if (dir <= XCB_EWMH_WM_MOVERESIZE_SIZE_TOPLEFT)
      resizemouse(NULL);
  } else if (e->type == ewmh._NET_MOVERESIZE_WINDOW) {
    if (!c->isfloating) togglefloating(NULL);
    int x = (e->data.data32[0] & (1 << 8))  ? (int)e->data.data32[1] : c->x;
    int y = (e->data.data32[0] & (1 << 9))  ? (int)e->data.data32[2] : c->y;
    int w = (e->data.data32[0] & (1 << 10)) ? (int)e->data.data32[3] : c->w;
    int h = (e->data.data32[0] & (1 << 11)) ? (int)e->data.data32[4] : c->h;
    resize(c, x, y, w, h);
  }
}

void unmapnotify(xcb_generic_event_t *ev) {
  xcb_unmap_notify_event_t *e = (xcb_unmap_notify_event_t *)ev;
  Client *c = wintoclient(e->window);
  if (c) {
    if (e->response_type & 0x80)
      setclientstate(c, XCB_ICCCM_WM_STATE_WITHDRAWN);
    else
      unmanage(c, false);
  }
}

void propertynotify(xcb_generic_event_t *ev) {
  xcb_property_notify_event_t *e = (xcb_property_notify_event_t *)ev;
  if (e->state == XCB_PROPERTY_DELETE) return;

  if (isdock(e->window) &&
      (e->atom == ewmh._NET_WM_STRUT || e->atom == ewmh._NET_WM_STRUT_PARTIAL)) {
    update_struts(e->window);
    return;
  }

  Client *c = wintoclient(e->window);
  if (!c) return;

  if (e->atom == XCB_ATOM_WM_HINTS) {
    updatewmhints(c);
  } else if (e->atom == XCB_ATOM_WM_NORMAL_HINTS) {
    updatesizehints(c);
  } else if (e->atom == XCB_ATOM_WM_NAME || e->atom == ewmh._NET_WM_NAME) {
    updatetitle(c);
  }
}

// checks if the window is a notification 
bool should_float(xcb_window_t w) {
  xcb_window_t trans = XCB_NONE;
  if (xcb_icccm_get_wm_transient_for_reply(conn, xcb_icccm_get_wm_transient_for(conn, w),
        &trans, NULL)) {
    if (trans != XCB_NONE) return true;
  }
  
  xcb_ewmh_get_atoms_reply_t wtype;
  if (!xcb_ewmh_get_wm_window_type_reply(&ewmh, xcb_ewmh_get_wm_window_type(&ewmh, w),
        &wtype, NULL)) {
    return false;
  }

  bool flt = false;
  for (uint32_t i = 0; i <wtype.atoms_len; i++) {
    xcb_atom_t a = wtype.atoms[i];
    if (a == ewmh._NET_WM_WINDOW_TYPE_DIALOG ||
        a == ewmh._NET_WM_WINDOW_TYPE_UTILITY ||
        a == ewmh._NET_WM_WINDOW_TYPE_SPLASH) {
      flt = true;
      break;
    }
  }
  xcb_ewmh_get_atoms_reply_wipe(&wtype);
  return flt;
}

// grabs win config
void configrequest(xcb_generic_event_t *ev) {
  xcb_configure_request_event_t *e = (xcb_configure_request_event_t *)ev;
  Client *c = wintoclient(e->window);

  if (c && !c->isfloating) {
    xcb_configure_notify_event_t ce = {
      .response_type = XCB_CONFIGURE_NOTIFY,
      .event = c->win,
      .window = c->win,
      .x = c->x, 
      .y = c->y,
      .width = c->w,
      .height = c->h,
      .border_width = c->bw, 
      .above_sibling = XCB_NONE,
      .override_redirect = 0
    };
    xcb_send_event(conn, 0, c->win, XCB_EVENT_MASK_STRUCTURE_NOTIFY, (char *)&ce);
    xcb_flush(conn);
    return;
  }
  
  uint32_t vals[7];
  int i = 0;
  
  if (e->value_mask & XCB_CONFIG_WINDOW_X) 
      vals[i++] = c ? (c->x = e->x) : e->x;

  if (e->value_mask & XCB_CONFIG_WINDOW_Y) 
      vals[i++] = c ? (c->y = e->y) : e->y;

  if (e->value_mask & XCB_CONFIG_WINDOW_WIDTH) 
      vals[i++] = c ? (c->w = e->width) : e->width;

  if (e->value_mask & XCB_CONFIG_WINDOW_HEIGHT) 
      vals[i++] = c ? (c->h = e->height) : e->height;

  if (e->value_mask & XCB_CONFIG_WINDOW_BORDER_WIDTH) 
      vals[i++] = e->border_width;

  if (e->value_mask & XCB_CONFIG_WINDOW_SIBLING) 
      vals[i++] = e->sibling;

  if (e->value_mask & XCB_CONFIG_WINDOW_STACK_MODE) 
      vals[i++] = e->stack_mode;

  xcb_configure_window(conn, e->window, e->value_mask, vals);
  xcb_flush(conn);
}

// toggles between floating mode for a win
void togglefloating(const Arg *arg) {
  (void)arg;
  Client *c = selmon->sel;
  if (!c || c->isfullscreen) return;

  c->isfloating = !c->isfloating;
  if (c->isfloating) {
    remove_node(selmon, c);
    
    int w = selmon->ww * 0.6;
    int h = selmon->wh * 0.6;

    resize(c, selmon->wx + (selmon->ww - w) /2, selmon->wy + (selmon->wh - h) / 2, w, h);

    uint32_t top = XCB_STACK_MODE_ABOVE;
    xcb_configure_window(conn, c->win, XCB_CONFIG_WINDOW_STACK_MODE, &top);
  }
  else {
    insert_node(selmon, c);
  }
  arrange(selmon);
}

// checks if a win is a bar and acts 
bool isdock(xcb_window_t w) {
  xcb_ewmh_get_atoms_reply_t wtype;
  if (!xcb_ewmh_get_wm_window_type_reply(&ewmh, xcb_ewmh_get_wm_window_type(&ewmh, w), 
          &wtype, NULL)) return false;

  bool dock = false;
  for (uint32_t i = 0; i < wtype.atoms_len; i++) {
    if (wtype.atoms[i] == ewmh._NET_WM_WINDOW_TYPE_DOCK) {
      dock = true;
      break;
    }
  }

  xcb_ewmh_get_atoms_reply_wipe(&wtype);
  return dock;
}

// un-focuses a window
void unfocus(Client *c) {
  if (!c) return;
  uint32_t norm_col = normbordercolor;
  xcb_change_window_attributes(conn, c->win, XCB_CW_BORDER_PIXEL, &norm_col);
  xcb_set_input_focus(conn, XCB_INPUT_FOCUS_POINTER_ROOT, root, XCB_CURRENT_TIME);
  xcb_ewmh_set_active_window(&ewmh, screen, XCB_NONE);
}

// 'warps' the cursor
void warp_pointer(Client *c) {
  if (!c) return;
  xcb_warp_pointer(conn, XCB_NONE, c->win, 0, 0, 0, 0, c->w / 2, c->h /2);
  xcb_flush(conn);
}

// checks direction
bool is_in_dir(int dir, int cur_cx, int cur_cy, int cand_cx, int cand_cy) {
  switch (dir) {
    case DIR_LEFT: return cand_cx < cur_cx;
    case DIR_RIGHT: return cand_cx > cur_cx;
    case DIR_UP: return cand_cy < cur_cy;
    case DIR_DOWN: return cand_cy > cur_cy;
  }
  return false;
}

// manages everything
void manage(xcb_window_t w, xcb_get_window_attributes_reply_t *wa) {
  (void)wa;
  
  if (isdock(w)) {
    xcb_map_window(conn, w);
    update_struts(w);
    xcb_flush(conn);
    return;
  }

  Client *c = calloc(1, sizeof(Client));
  if (!c) die("Err: calloc failed\n");

  c->win = w;
  c->mon = selmon;
  c->tags = c->mon->tagset[c->mon->seltags];
  c->bw = borderpx;
  c->isfloating = should_float(w);

  updatetitle(c);
  updatesizehints(c);
  updatewmhints(c); 
  apply_rules(c);

  for (uint32_t i = 0; i < LENGTH(tags); i++) {
    if (c->tags & (1 << i)) {
      xcb_ewmh_set_wm_desktop(&ewmh, c->win, i);
      break;
    }
  }

  uint32_t mask = XCB_EVENT_MASK_ENTER_WINDOW |
                  XCB_EVENT_MASK_FOCUS_CHANGE |
                  XCB_EVENT_MASK_PROPERTY_CHANGE |
                  XCB_EVENT_MASK_STRUCTURE_NOTIFY;
  
  uint32_t border_col = normbordercolor;

  xcb_change_window_attributes(conn, w, XCB_CW_EVENT_MASK, &mask);
  xcb_change_window_attributes(conn, w, XCB_CW_BORDER_PIXEL, &border_col);
 
  grabbuttons(c);

  attach(c);
  attachstack(c);

  if (c->isfloating) {
    int w_px = 600;
    int h_px = 400;
  
    xcb_get_geometry_reply_t *geom = 
        xcb_get_geometry_reply(conn, xcb_get_geometry(conn, w), NULL);

    if (geom) {
      if (geom->width > 0)  w_px = geom->width;
      if (geom->height > 0) h_px = geom->height;
      free(geom);
    }
    
    resize(c, c->mon->wx + (c->mon->ww - w_px) / 2, c->mon->wy + (c->mon->wh - h_px) / 2,
            w_px, h_px);

    uint32_t top = XCB_STACK_MODE_ABOVE;
    xcb_configure_window(conn, w, XCB_CONFIG_WINDOW_STACK_MODE, &top);
  }
  else {
    insert_node(c->mon, c);
  }
  
  setclientstate(c, XCB_ICCCM_WM_STATE_NORMAL);
  xcb_map_window(conn, w);

  xcb_ewmh_get_atoms_reply_t state;
  if (xcb_ewmh_get_wm_state_reply(&ewmh,
      xcb_ewmh_get_wm_state(&ewmh, w), &state, NULL)) {
    for (uint32_t i = 0; i < state.atoms_len; i++) {
      if (state.atoms[i] == ewmh._NET_WM_STATE_FULLSCREEN) {
        setfullscreen(c, true);
        break;
      }
    }
    xcb_ewmh_get_atoms_reply_wipe(&state);
  }

  arrange(c->mon);
  focus(c);
  
  update_client_list();

  xcb_flush(conn);
}

// un does manage
void unmanage(Client *c, bool destroyed) {
  Monitor *m = c->mon;

  if (!c->isfloating) remove_node(m, c);
  detach(c);
  detachstack(c);

  if (!destroyed) {
    uint32_t bw = (uint32_t)c->oldbw;
    xcb_configure_window(conn, c->win, XCB_CONFIG_WINDOW_BORDER_WIDTH, &bw);
    setclientstate(c, XCB_ICCCM_WM_STATE_WITHDRAWN);
  }

  free(c);
  focus(NULL);
  arrange(m);
  update_client_list();
  xcb_flush(conn);
}

// resizes a window
void resize(Client *c, int x, int y, int w, int h) {
  if (c->isfloating && !c->isfullscreen) applysizehints(c, &x, &y, &w, &h);

  c->x = x;
  c->y = y;
  c->w = w;
  c->h = h;

  uint32_t vals[] = { (uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h, (uint32_t)c->bw };
  
  xcb_configure_window(conn, c->win, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y |
                                 XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT |
                                 XCB_CONFIG_WINDOW_BORDER_WIDTH, vals);
}

// creates windows with relation to others 
Node *create_leaf(Client *c) {
  Node *n = calloc(1, sizeof(Node));
  if (!n) 
    die("fatal: calloc failed on Node\n");
  n->split = SPLIT_NONE;
  n->ratio = 0.5;
  n->client = c;
  return n;
}

// finds a specific leaf
Node *find_leaf(Node *n, Client *c) {
  if (!n || !c) return NULL;
  if (n->split == SPLIT_NONE) 
    return (n->client == c) ? n : NULL;

  Node *found = find_leaf(n->first, c);
  return found ? found : find_leaf(n->second, c);
}

//inserts a window inbetween
void insert_node(Monitor *m, Client *c) {
  Node **root_ptr = &m->trees[m->curtag];
  Node *new_leaf = create_leaf(c);

  if (!*root_ptr) {
    *root_ptr = new_leaf;
    return;
  } 
  
  Node *target = find_leaf(*root_ptr, m->sel);
  if (!target) target = *root_ptr;

  Node *old_copy = create_leaf(target->client);
  old_copy->split = target->split;
  old_copy->ratio = target->ratio;
  old_copy->first = target->first;
  old_copy->second = target->second;
  if (old_copy->first) old_copy->first->parent = old_copy;
  if (old_copy->second) old_copy->second->parent = old_copy;
  
  target->split = m->next_split;
  target->ratio = 0.5;
  target->client = NULL;
  target->first = old_copy;
  target->second = new_leaf;
  old_copy->parent = target;
  new_leaf->parent = target;
}

// removes a window
void remove_node(Monitor *m, Client *c) {
  Node **root_ptr = &m->trees[m->curtag];
  Node *leaf = find_leaf(*root_ptr, c);
  if (!leaf) return;

  Node *parent = leaf->parent;
  if (!parent) {
    *root_ptr = NULL;
    free(leaf);
    return;
  }  
  
  Node *sibling = (parent->first == leaf) ? parent->second : parent->first;
  Node *grandparent = parent->parent;
  sibling->parent = grandparent;

  if (!grandparent) {
    *root_ptr = sibling;
  }
  else if (grandparent->first == parent) {
    grandparent->first = sibling;
  }
  else {
    grandparent->second = sibling;
  }

  free(leaf);
  free(parent);
}

// arranges the whole window layout
void arrange_tree(Node *n, int x, int y, int w, int h) {
  if (!n) return;
  
  if (n->split == SPLIT_NONE) {
    if (n->client) {
      int gw = w - (2 * n->client->bw) - (2 * gappx);
      int gh = h - (2 * n->client->bw) - (2 * gappx);
      resize(n->client, x + gappx, y + gappx, MAX(50, gw), MAX(50, gh));
    }
    return;
  }

  if (n->split == SPLIT_H) {
    int w1 = (int)(w * n->ratio);
    arrange_tree(n->first, x, y, w1, h);
    arrange_tree(n->second, x + w1, y, w - w1, h);
  }
  else {
    int h1 = (int)(h * n->ratio);
    arrange_tree(n->first, x, y, w, h1);
    arrange_tree(n->second, x, y + h1, w, h - h1);
  }
}

// sets the window split type
void setsplit(const Arg *arg) {
  selmon->next_split = arg->i;

  Node *leaf = find_leaf(selmon->trees[selmon->curtag], selmon->sel);
  if (leaf && leaf->parent) {
    leaf->parent->split = arg->i;
    arrange(selmon);
  }
}

//resizes 2 split windows
void resizesplit(const Arg *arg) {
  Node *leaf = find_leaf(selmon->trees[selmon->curtag], selmon->sel);
  if (!leaf || !leaf->parent) return;

  double next = leaf->parent->ratio + arg->f;
  if (next < 0.1 || next > 0.9) return;

  leaf->parent->ratio = next;
  arrange(selmon);
}

// arranges the whole layout
void arrange(Monitor *m) {
  for (Client *c = m->stack; c; c = c->snext) {
    if (ISVISIBLE(c)) {
      setclientstate(c, XCB_ICCCM_WM_STATE_NORMAL);
      uint32_t pos[] = { (uint32_t)c->x, (uint32_t)c->y };
      xcb_configure_window(conn, c->win, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, pos);
    } else {
      setclientstate(c, XCB_ICCCM_WM_STATE_ICONIC);
      uint32_t off[] = { (uint32_t)(c->w * -2), (uint32_t)c->y };
      xcb_configure_window(conn, c->win, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y, off);
    }
  }
  if (m->lt[m->sellt]->arrange) {
    m->lt[m->sellt]->arrange(m);
  }
  else {
    arrange_tree(m->trees[m->curtag], m->wx, m->wy, m->ww, m->wh);
  }

  xcb_flush(conn);
}

// handles focus
void focus(Client *c) {
  if (!c || !ISVISIBLE(c))
    for (c = selmon->stack; c && !ISVISIBLE(c); c = c->snext);

  if (selmon->sel && selmon->sel != c) {
    uint32_t norm_col = normbordercolor;
    xcb_change_window_attributes(conn, selmon->sel->win, XCB_CW_BORDER_PIXEL, &norm_col);
  }
  if (c) {
    if (c->isurgent) seturgent(c, false);
    detachstack(c);
    attachstack(c);
    uint32_t sel_col = selbordercolor;
  
    if (selmon->lt[selmon->sellt]->arrange == monocle && !c->isfloating) {
      uint32_t top = XCB_STACK_MODE_ABOVE;
      xcb_configure_window(conn, c->win, XCB_CONFIG_WINDOW_STACK_MODE, &top);
    }
  
    xcb_change_window_attributes(conn, c->win, XCB_CW_BORDER_PIXEL, &sel_col);

    if (!c->neverfocus) {
      xcb_set_input_focus(conn, XCB_INPUT_FOCUS_POINTER_ROOT, c->win, XCB_CURRENT_TIME);
      xcb_ewmh_set_active_window(&ewmh, screen, c->win);
    }
    sendevent(c->win, wmatom[WMTakeFocus], XCB_EVENT_MASK_NO_EVENT,
              wmatom[WMTakeFocus], XCB_CURRENT_TIME, 0, 0, 0);
  
  }
  else {
    xcb_set_input_focus(conn, XCB_INPUT_FOCUS_POINTER_ROOT, root, XCB_CURRENT_TIME);
    xcb_ewmh_set_active_window(&ewmh, screen, XCB_NONE);
  }

  selmon->sel = c;  
  update_client_list();
  xcb_flush(conn);
}

void viewprev(const Arg *arg) {
  (void)arg;
  if (selmon->prevtag < 1 || selmon->prevtag > LENGTH(tags)) return;
  Arg a = {
    .ui = 1 << (selmon->prevtag - 1)
  };
  view(&a);
}

// launches a app window
void spawn(const Arg *arg) {
  if (fork() == 0) {
    if (conn) close(xcb_get_file_descriptor(conn));
    setsid();
    execvp(((char **)arg->v)[0], (char **)arg->v);

    char buf[256];
    snprintf(buf, sizeof(buf), "Failed to launch '%s': %s", 
            ((char **)arg->v)[0], strerror(errno));
    execlp("notify-send", "notify-send", "-u", "critical", "-a", 
           WM_NAME, "Spawn Error", buf, (char *)NULL);

    exit(EXIT_FAILURE);
  }
}

// handles the view
void view(const Arg *arg) {
  if ((arg->ui & TAGMASK) == selmon->tagset[selmon->seltags]) return;
  selmon->seltags ^= 1;
  if (arg->ui & TAGMASK) {
    selmon->tagset[selmon->seltags] = arg->ui & TAGMASK;
    selmon->prevtag = selmon->curtag;
    for (uint32_t i = 0; i < LENGTH(tags); i++) {
      if ((arg->ui & TAGMASK) & (1 << i)) {
        selmon->curtag = i + 1;
        break;
      }
    }
  }

  update_ewmh_desktop();
  focus(NULL);
  selmon->lt[selmon->sellt] = selmon->lts[selmon->curtag];
  arrange(selmon);
}

// kills the client (not irl)
void killclient(const Arg *arg) {
  (void)arg;
  if (!selmon->sel) return;
  if (!send_wm_delete(selmon->sel->win)) {
    xcb_kill_client(conn, selmon->sel->win);
    xcb_flush(conn);
  }
}

// finally cleans up all the vars
void cleanup(void) {
  free_keys();
  free_rules();
  while (mons) cleanupmon(mons);
  clean_cursor();
  if (syms) xcb_key_symbols_free(syms);
  xcb_destroy_window(conn, wm_check_win);
  xcb_ewmh_connection_wipe(&ewmh);
}

// scans the wm for any updates
void scan(void) {
  xcb_query_tree_reply_t *tree = 
      xcb_query_tree_reply(conn, xcb_query_tree(conn, root), NULL);
  if (!tree) return;
  int len = xcb_query_tree_children_length(tree);
  xcb_window_t *wins = xcb_query_tree_children(tree);
  for (int i = 0; i < len; i ++) {
    xcb_get_window_attributes_reply_t *wa = 
      xcb_get_window_attributes_reply(conn, xcb_get_window_attributes(conn, wins[i]), NULL);
      if (wa && !wa->override_redirect && wa->map_state == XCB_MAP_STATE_VIEWABLE)
        manage(wins[i], wa);
      free(wa);
  }
  free(tree);
}

// maps the request
void maprequest(xcb_generic_event_t *ev) {
  xcb_map_request_event_t *e = (xcb_map_request_event_t *)ev;
  if (wintoclient(e->window)) return;

  xcb_get_window_attributes_reply_t *wa = 
    xcb_get_window_attributes_reply(conn, xcb_get_window_attributes(conn, e->window), NULL);
  
  if (!wa) return;

  if (!wa->override_redirect) manage(e->window, wa);

  free(wa);
}

// destroys a floating notification window
void destroynotify(xcb_generic_event_t *ev) {
  xcb_destroy_notify_event_t *e = (xcb_destroy_notify_event_t *)ev;
  Client *c = wintoclient(e->window);
  if (c) unmanage(c, true);
}

void enternotify(xcb_generic_event_t *ev) {
  xcb_enter_notify_event_t *e = (xcb_enter_notify_event_t *)ev;
  if ((e->mode != XCB_NOTIFY_MODE_NORMAL || e->detail == XCB_NOTIFY_DETAIL_INFERIOR) &&
        e->event != root) return;
  Client *c = wintoclient(e->event);
  if (!c) return;

  if (c->mon != selmon) {
    unfocus(selmon->sel);
    selmon = c->mon;
  }

  if (c != selmon->sel) focus(c);
}

// handles keypress
void keypress(xcb_generic_event_t *ev) {
  xcb_key_press_event_t *e = (xcb_key_press_event_t *)ev;
  xcb_keysym_t keysym = xcb_key_symbols_get_keysym(syms, e->detail, 0);
  uint16_t ignore = numlockmask | XCB_MOD_MASK_LOCK | XCB_MOD_MASK_2;
  uint16_t clean = e->state &  ~ignore;

  for (uint16_t i = 0; i < num_keys; i++) {
    uint16_t mod = dyn_keys[i].mod &  ~ignore;
    if (keysym == dyn_keys[i].keysym && mod == clean && dyn_keys[i].func) {
      dyn_keys[i].func(&(dyn_keys[i].arg));
    }
  }
}

void scratchpad_move(const Arg *arg) {
  (void)arg;
  Client *c = selmon->sel;
  if (!c || c->isfullscreen) return;
  
  if (!c->isfloating) {
    remove_node(selmon, c);
    c->isfloating = true;
  }

  c->isscratchpad = true;
  c->tags = 0;

  focus(NULL);
  arrange(selmon);
}

void scratchpad_toggle(const Arg *arg) {
  (void)arg;
  Client *found = NULL;
  
  for (Monitor *m = mons; m && !found; m = m->next) {
    for (Client *c = m->clients; c; c= c->next) {
      if (c->isscratchpad) {
        found = c;
        break;
      }
    }
  }
  if (!found) return;

  if (found->mon != selmon) {
    detach(found);
    detachstack(found);
    found->mon = selmon;
    attach(found);
    attachstack(found);
  }

  if (ISVISIBLE(found)) {
    found->tags = 0;
    focus(NULL);
    arrange(selmon);
  }
  else {
    found->tags = selmon->tagset[selmon->seltags];
    int w = selmon->ww * 0.65;
    int h = selmon->wh * 0.65;
    resize(found, selmon->wx + (selmon->ww - w) / 2,
           selmon->wy + (selmon->wh - h) / 2, w, h);
    uint32_t top = XCB_STACK_MODE_ABOVE;
    xcb_configure_window(conn, found->win, XCB_CONFIG_WINDOW_STACK_MODE, &top);
    arrange(selmon);
    focus(found);
  }
}

// the main run loop
void run(void) {
  xcb_generic_event_t *ev;
  while (running && (ev = xcb_wait_for_event(conn))) {
    switch (ev->response_type &  ~0x80) {
      case XCB_MAP_REQUEST:       maprequest(ev); break;
      case XCB_UNMAP_NOTIFY:      unmapnotify(ev); break;
      case XCB_DESTROY_NOTIFY:    destroynotify(ev); break;
      case XCB_ENTER_NOTIFY:      enternotify(ev); break;
      case XCB_KEY_PRESS:         keypress(ev); break;
      case XCB_CONFIGURE_REQUEST: configrequest(ev); break;
      case XCB_CLIENT_MESSAGE:    clientmessage(ev); break;
      case XCB_BUTTON_PRESS:      buttonpress(ev); break;
      case XCB_PROPERTY_NOTIFY:   propertynotify(ev); break;

      case XCB_MAPPING_NOTIFY: {
        xcb_mapping_notify_event_t *me = (xcb_mapping_notify_event_t *)ev;
        xcb_refresh_keyboard_mapping(syms, me);
        if (me->request == XCB_MAPPING_KEYBOARD) g_keys();
        break;
      }

      default : 
        if (randr_base && (ev->response_type & ~0x80) ==
           randr_base + XCB_RANDR_SCREEN_CHANGE_NOTIFY) if (updategeom()) arrange(selmon);
        break;
    }
    free(ev);
  }
}

// handles tags
void tag(const Arg *arg) {
  if (!selmon->sel || !(arg->ui & TAGMASK)) return;

  Client *c = selmon->sel;
   if (!c->isfloating) remove_node(selmon, c);

  c->isscratchpad = false;

  c->tags = arg->ui & TAGMASK;

  uint32_t old_tag = selmon->curtag;
  for (uint32_t i = 0; i < LENGTH(tags); i++) {
    if (c->tags & (1 << i)) {
      xcb_ewmh_set_wm_desktop(&ewmh, c->win, i);
      if (!c->isfloating) {
        selmon->curtag = i +1;
        insert_node(selmon, c);
      }
      break;
    }
  }
  selmon->curtag = old_tag;

  focus(NULL);
  arrange(selmon);
}

// grabs keys
void g_keys(void) {
  updatenumlockmask();
   
  uint16_t modifiers[] = { 0, XCB_MOD_MASK_LOCK, numlockmask, XCB_MOD_MASK_2,
                   numlockmask | XCB_MOD_MASK_LOCK, XCB_MOD_MASK_2 | XCB_MOD_MASK_LOCK };

  xcb_ungrab_key(conn, XCB_GRAB_ANY, root, XCB_MOD_MASK_ANY);
  
  for (uint32_t i = 0; i < num_keys; i++) {
    xcb_keycode_t *codes = xcb_key_symbols_get_keycode(syms, dyn_keys[i].keysym);
    if (!codes) continue;

    for (xcb_keycode_t *kc = codes; *kc != XCB_NO_SYMBOL; kc++) {
      for (uint32_t m =0; m < LENGTH(modifiers); m++) {
        xcb_grab_key(conn, 1, root, dyn_keys[i].mod | modifiers[m],
                     *kc, XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC);
      }
    }
    free(codes);
  }
  xcb_flush(conn);
}

// handles num lock key
void updatenumlockmask(void) {
     xcb_get_modifier_mapping_reply_t* reply =
      xcb_get_modifier_mapping_reply(conn, xcb_get_modifier_mapping(conn), &err);
   testErr();
   xcb_keycode_t *codes = xcb_get_modifier_mapping_keycodes(reply);
   xcb_keycode_t target, *temp;
   unsigned int i, j;

   if((temp = xcb_key_symbols_get_keycode(syms, XK_Num_Lock)))
   {
      target = *temp;
      free(temp);
   }
   else
   {
      free(reply);
      return;
   }

   for(i = 0; i < 8; i++)
      for(j = 0; j < reply->keycodes_per_modifier; j++)
         if(codes[i * reply->keycodes_per_modifier + j] == target)
            numlockmask = (1 << i);
   free(reply);
}

Client *wintoclient(xcb_window_t w) {
  for (Monitor *m = mons; m; m = m->next) {
    for (Client *c = m->clients; c; c = c->next) {
      if (c->win == w) return c;
    }
  }
  return NULL;
}

// gets window from a mon type
Monitor *wintomon(xcb_window_t w) {
  if (w == root) {
    xcb_query_pointer_reply_t *p = 
      xcb_query_pointer_reply(conn, xcb_query_pointer(conn, root), NULL);

    if (p) {
      int x = p->root_x, y = p->root_y;
      free(p);
      for (Monitor *m = mons; m; m = m->next)
        if (x>=m->mx && x<m->mx + m->mw && y>=m->my && y<m->my + m->mh) return m;
    }
  }

  Client *c = wintoclient(w);
  return c ? c->mon : selmon;
}

// ewmh setup
void s_ewmh(void) {
  wmatom[WMProtocols] = getatom("WM_PROTOCOLS");
  wmatom[WMDelete]    = getatom("WM_DELETE_WINDOW");
  wmatom[WMState]     = getatom("WM_STATE");
  wmatom[WMTakeFocus] = getatom("WM_TAKE_FOCUS");

  xcb_intern_atom_cookie_t *cookies = xcb_ewmh_init_atoms(conn, &ewmh);
  xcb_ewmh_init_atoms_replies(&ewmh, cookies, NULL);

  xcb_atom_t supported[] = {
    ewmh._NET_SUPPORTED,
    ewmh._NET_SUPPORTING_WM_CHECK,
    ewmh._NET_WM_NAME,
    ewmh._NET_ACTIVE_WINDOW,
    ewmh._NET_CLIENT_LIST,
    ewmh._NET_CLIENT_LIST_STACKING,
    ewmh._NET_NUMBER_OF_DESKTOPS,
    ewmh._NET_CURRENT_DESKTOP,
    ewmh._NET_DESKTOP_NAMES,
    ewmh._NET_DESKTOP_VIEWPORT,
    ewmh._NET_WM_DESKTOP,
    ewmh._NET_WM_STATE,
    ewmh._NET_WM_STATE_FULLSCREEN,
    ewmh._NET_WM_STATE_DEMANDS_ATTENTION,
    ewmh._NET_WM_WINDOW_TYPE,
    ewmh._NET_WM_WINDOW_TYPE_DOCK,
    ewmh._NET_WM_WINDOW_TYPE_DIALOG,
    ewmh._NET_WM_WINDOW_TYPE_UTILITY,
    ewmh._NET_WM_WINDOW_TYPE_SPLASH,
    ewmh._NET_WM_STRUT,
    ewmh._NET_WM_STRUT_PARTIAL,
    ewmh._NET_CLOSE_WINDOW,
    ewmh._NET_MOVERESIZE_WINDOW,
    ewmh._NET_WM_MOVERESIZE,
  };
  xcb_ewmh_set_supported(&ewmh, screen, LENGTH(supported), supported);

  wm_check_win = xcb_generate_id(conn);
  xcb_create_window(conn, XCB_COPY_FROM_PARENT, wm_check_win, root, 
                    -1,-1,1,1,0, XCB_WINDOW_CLASS_INPUT_ONLY,
                    XCB_COPY_FROM_PARENT, 0, NULL);

  xcb_ewmh_set_supporting_wm_check(&ewmh, root, wm_check_win);
  xcb_ewmh_set_supporting_wm_check(&ewmh, wm_check_win, wm_check_win);
  xcb_ewmh_set_wm_name(&ewmh, wm_check_win, strlen(WM_NAME), WM_NAME);

  xcb_ewmh_set_number_of_desktops(&ewmh, screen, LENGTH(tags));
  xcb_ewmh_set_current_desktop(&ewmh, screen, 0);

  char names_buf[256];
  size_t pos = 0;
  for (size_t i = 0; i < LENGTH(tags) && pos < sizeof(names_buf); i++) {
    size_t len = strlen(tags[i].name) + 1;
    if (pos + len <= sizeof(names_buf)) {
      memcpy(names_buf + pos, tags[i].name, len);
      pos += len;
    }
  }
  xcb_ewmh_set_desktop_names(&ewmh, screen, pos, names_buf);

  xcb_ewmh_coordinates_t viewport[] = { { 0, 0 } };
  xcb_ewmh_set_desktop_viewport(&ewmh, screen, 1, viewport);  
}

// cursor setup
void s_cursor(void) {
  if (cursor_theme[0] != '\0') {
    setenv("XCURSOR_THEME", cursor_theme, 1);
  }
  if (cursor_size > 0) {
    char size_str[16];
    snprintf(size_str, sizeof(size_str), "%d", cursor_size);
    setenv("XCURSOR_SIZE", size_str, 1);
  }

  xcb_cursor_context_t *ctx;
  if (xcb_cursor_context_new(conn, xscreen, &ctx) < 0) {
    die("FATAL: cursor could not load");
  }

  const char *names[CurLast] = {
    [CurNormal] = "left_ptr",
    [CurResize] = "sizing",
    [CurMove] = "grabbing"
  };

  for (int i = 0; i < CurLast; i++) {
    if (cursor[i]) xcb_free_cursor(conn, cursor[i]);
    cursor[i] = xcb_cursor_load_cursor(ctx, names[i]);
  }
  
  xcb_cursor_context_free(ctx);
  xcb_change_window_attributes(conn, root, XCB_CW_CURSOR, &cursor[CurNormal]);
  xcb_flush(conn);
}

// frees up cursor vars
void clean_cursor(void) {
  for (int i = 0; i < CurLast; i++) {
    xcb_free_cursor(conn, cursor[i]);
    cursor[i] = XCB_NONE;
  }
}

// updates ewmh workspaces count
void update_ewmh_desktop(void) {
  uint32_t tagset = selmon->tagset[selmon->seltags];
  uint32_t current = 0;

  for (uint32_t i = 0; i < LENGTH(tags); i++) {
    if (tagset & (1 << i)) {
      current = i;
      break;
    }
  }
  xcb_ewmh_set_current_desktop(&ewmh, screen, current);
}

// attaches a window
void attach(Client *c) {
  c->next = c->mon->clients;
  c->mon->clients = c;
}

// attaches a stack
void attachstack(Client *c) {
  c->snext = c->mon->stack;
  c->mon->stack = c;
}

// opposite of attach
void detach(Client *c) {
  Client **tc;
  
  for (tc = &c->mon->clients; *tc && *tc != c; tc = &(*tc)->next);
  *tc = c->next;
}

void detachstack(Client *c) {
  Client **tc, *t;

  for (tc = &c->mon->stack; *tc && *tc != c; tc = &(*tc)->snext);
  *tc = c->snext;

  if (c == c->mon->sel) {
    for (t = c->mon->stack; t && !ISVISIBLE(t); t = t->snext);
    c->mon->sel = t;
  }
}

// cleans up all the montitors
void cleanupmon(Monitor *mon) {
  Monitor *m;
  
  if (mon == mons) {
    mons = mons->next;
  }
  else {
    for (m = mons; m && m->next != mon; m = m->next);
    m->next = mon->next;
  }

  free(mon);
}

// handler of zombie processes
void sigchld(int i) {
  (void)i;

  if (signal(SIGCHLD, sigchld) == SIG_ERR) {
    die("cant install SIGCHLD");
  }
  while(0 < waitpid(-1, NULL, WNOHANG));
}

// sets space of a bar
void updatebarpos(Monitor *m) {
  m->wx = m->mx;
  m->wy = m->my;
  m->ww = m->mw;
  m->wh = m->mh;

  xcb_query_tree_reply_t *tree =
    xcb_query_tree_reply(conn, xcb_query_tree(conn, root), NULL);
  if (!tree) return;

  int len = xcb_query_tree_children_length(tree);
  xcb_window_t *wins = xcb_query_tree_children(tree);

  for (int i = 0; i < len; i++) {
    if (!isdock(wins[i])) continue;

    xcb_ewmh_wm_strut_partial_t strut;
    if (!xcb_ewmh_get_wm_strut_partial_reply(&ewmh,
        xcb_ewmh_get_wm_strut_partial(&ewmh, wins[i]), &strut, NULL)) {
      continue;
    }

    // Check if dock belongs to this monitor
    xcb_get_geometry_reply_t *g =
      xcb_get_geometry_reply(conn, xcb_get_geometry(conn, wins[i]), NULL);
    if (!g) continue;

    bool on_mon = (g->x >= m->mx && g->x < m->mx + m->mw &&
                   g->y >= m->my && g->y < m->my + m->mh);
    free(g);
    if (!on_mon) continue;

    if (strut.top > 0) {
      int top = (int)strut.top - m->my;
      if (top > 0) { m->wy += top; m->wh -= top; }
    }
    if (strut.bottom > 0) {
      int bot = (int)strut.bottom - (sh - (m->my + m->mh));
      if (bot > 0) { m->wh -= bot; }
    }
    if (strut.left > 0) {
      int left = (int)strut.left - m->mx;
      if (left > 0) { m->wx += left; m->ww -= left; }
    }
    if (strut.right > 0) {
      int right = (int)strut.right - (sw - (m->mx + m->mw));
      if (right > 0) { m->ww -= right; }
    }
  }
  free(tree);
}

// updates struts for ewmh support
void update_struts(xcb_window_t win) {
  uint32_t mask = XCB_EVENT_MASK_PROPERTY_CHANGE | XCB_EVENT_MASK_STRUCTURE_NOTIFY;
  xcb_change_window_attributes(conn, win, XCB_CW_EVENT_MASK, &mask);

  for (Monitor *m = mons; m; m = m->next) {
    updatebarpos(m);
    arrange(m);
  }
}

// creates a monitor
Monitor *createmon(void) {
  Monitor *m;
  int i, numtags = LENGTH(tags) + 1;

  if(!(m = (Monitor *)calloc(1, sizeof(Monitor))))
    die("fatal: could not malloc() %u bytes\n", sizeof(Monitor));

  if(!(m->mfacts = calloc(numtags, sizeof(double))))
    die("fatal: could not malloc() %u bytes\n", sizeof(double) * numtags);

  if(!(m->nmasters = calloc(numtags, sizeof(int))))
    die("fatal: could not malloc() %u bytes\n", sizeof(int) * numtags);

  if(!(m->lts = calloc(numtags, sizeof(Layout *))))
    die("fatal: could not malloc() %u bytes\n", sizeof(Layout *) * numtags);
  
  if(!(m->trees = calloc(numtags, sizeof(Node *))))
    die("fatal: calloc failed on trees\n");

   m->next_split = SPLIT_H;
   m->tagset[0] = m->tagset[1] = 1;
   m->mfacts[0] = mfact;
   m->nmasters[0] = nmaster;
   m->lts[0] = &layouts[0];
   m->curtag = m->prevtag = 1;

  for(i = 1; i < numtags; i++) {
     m->mfacts[i] = tags[i - 1].mfact < 0 ? mfact : tags[i - 1].mfact;
     m->nmasters[i] = tags[i - 1].nmaster < 0 ? nmaster : tags[i - 1].nmaster;
     m->lts[i] = tags[i - 1].layout;
  }
  m->lt[0] = m->lts[m->curtag];
  m->lt[1] = &layouts[1 % LENGTH(layouts)];
  strncpy(m->ltsymbol, m->lt[0]->symbol, sizeof m->ltsymbol);
  return m;
}

// updates the geometery of the screen
bool updategeom(void) {
  bool dirty = false;
  
  xcb_randr_get_screen_resources_current_cookie_t res_c = 
    xcb_randr_get_screen_resources_current(conn, root);

  xcb_randr_get_screen_resources_current_reply_t *res = 
    xcb_randr_get_screen_resources_current_reply(conn, res_c, NULL);

  if (!res) {
    if (!mons) mons = createmon();
    if (mons->mw != sw || mons->mh != sh) {
      dirty = true;
      mons->mw = mons->ww = sw;
      mons->mh = mons->wh = sh;
      updatebarpos(mons);
    }
    return dirty;
  }
  int len = xcb_randr_get_screen_resources_current_crtcs_length(res);
  xcb_randr_crtc_t *crtcs = xcb_randr_get_screen_resources_current_crtcs(res);

  xcb_rectangle_t unique[len];
  int nn = 0;

  for (int i = 0; i < len; ++i) {
    xcb_randr_get_crtc_info_cookie_t info_c =
      xcb_randr_get_crtc_info(conn, crtcs[i], res->config_timestamp);

    xcb_randr_get_crtc_info_reply_t *info = xcb_randr_get_crtc_info_reply(
      conn, info_c, NULL
    );

    if (info && info->num_outputs > 0 && info->width > 0 && info->height > 0) {
      unique[nn++] = (xcb_rectangle_t){ info->x, info->y, info->width, info->height };
    }
    free(info);
  }
  free(res);

  Monitor *m;
  int n = 0;
  for (m = mons; m; m = m->next) n++;

  if (nn > 0) {
    while (n < nn) {
      for (m = mons; m && m->next; m = m->next);
      if (m) { 
        m->next = createmon();
      }
      else {
        mons = createmon();
      } 
  
      n++;
      dirty = 1;
    }
  int i = 0;
  for (m = mons; i < nn && m; m = m->next, i++) {
    if (i >= n || unique[i].x != m->mx || unique[i].y != m->my ||
        unique[i].width != m->mw || unique[i].height != m->mh)
    {
      dirty = true;
      m->num = i;
      m->mx = m->wx = unique[i].x;
      m->my = m->wy = unique[i].y;
      m->mw = m->ww = unique[i].width;
      m->mh = m->wh = unique[i].height;
      updatebarpos(m);
    }
  }
  while (n > nn) {
    for (m = mons; m&& m->next; m = m->next);
    while (m->clients)
    {
      Client *c = m->clients;
      m->clients = c->next;
      detachstack(c);
      c->mon = mons;
      attach(c);
      attachstack(c);
    }
    if (m == selmon) selmon = mons;
    cleanupmon(m);
    n--;
    dirty = true;
  }
  } 
  else {
    if (!mons) mons = createmon();
    if (mons->mw != sw || mons->mh != sh) {
      dirty = true;
      mons->mx = mons->wx = 0;
      mons->my = mons->wy = 0;
      mons->mw = mons->ww = sw;
      mons->mh = mons->wh = sh;
      updatebarpos(mons);
    }
  }

  if (dirty) {
    selmon = mons;
    Monitor *m_ptr = wintomon(root);
    if (m_ptr) selmon = m_ptr;    
  }
  if (!selmon) selmon = mons;
  
  return dirty;
}

// a toast notifictaion handler to send notifications inside the wm
void notify(const char *urgency, const char *summary, const char *body) {
  if (fork() == 0) {
    if (conn) close(xcb_get_file_descriptor(conn));
    setsid();
    execlp("notify-send", "notify-send", "-u", 
            urgency, "-a", WM_NAME, summary, body, (char *)NULL);
    exit(EXIT_FAILURE);
  }
}

// kill all processes and sucides in case of an error
void die(const char *errstr, ...) {
  char buf[256];
  va_list ap;
  va_start(ap, errstr);
  vsnprintf(buf, sizeof(buf), errstr, ap);
  va_end(ap);

  fprintf(stderr, "%s", buf);
  notify("critical", "txwm Fatal Error", buf);  

  exit(EXIT_FAILURE); 
}

// sigchld helper
void sigint (int i) {
  (void)i;
  running = 0;
}

// seizes control to check for any other wm already running
void checkotherwm(void) {
  uint32_t values[] = { XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT };
  xcb_void_cookie_t wm_cookie = 
    xcb_change_window_attributes_checked(conn, root, XCB_CW_EVENT_MASK, values);

  err = xcb_request_check(conn, wm_cookie);
  if(err){
    fprintf(stderr, "error code: %i\n", err->error_code);
    free(err);
    die("I was not alone.");
  }
}

//------------------------------------
// THE MAIN FUNCTION
//------------------------------------

int main () {
  signal(SIGINT, sigint);

  // sets locale
  if (!setlocale(LC_ALL, "")) {
    fputs("warn: no locale supported\n", stderr);
  }

  // sets connection up
  conn = xcb_connect(NULL, &screen);
  if (xcb_connection_has_error(conn)) {
    die("Err: cant open conn");
  }

  // declares the actual screen
  xscreen = xcb_aux_get_screen(conn, screen);
  if (!xscreen) {
    xcb_disconnect(conn);
    die("Err: cant get screen");
  }  

  // sets root window
  root = xscreen->root;

  // starts to call all the functions
  checkotherwm();
  setup();
  scan();
  run();
  cleanup();

  // ends the connection and returns
  xcb_disconnect(conn);
  return(EXIT_SUCCESS);
}
