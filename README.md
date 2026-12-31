<p align="left">
  <img src="https://github.com/985479861-TXT/txwm/blob/main/img/logo.png"
    width="128px" 
    alt="TXWM">
</p>

# txwm 
<sub>*txwm stands for txt's wm btw*<sub>

---

**txwm is a minimalist, retro, Xorg/xcb, not vibecoded, tiling wm.**
  
txwm is single handedly made by me (12 at the time, btw) to act as a minimalist alternative for the i3wm. It has almost all the features of a normal wm and more yet to come. It stays free of bloat with less than 3,000 lines of code. 
It still has many features such as:

- External configuration (like i3)
- Tiling layout
- Pure C with XCB and Xorg
- BSP tiling
- Multi-Monitor support
- EWMH and ICCCM support (only the barebones)

The wm is quiet new and still has replaced my daily driver (i3wm). It is still only a base with many lacking features. 
It is fast since it uses **XCB** instead of **Xlib** to provide the best performance. 
**More features are still coming.**

<p align="left">
  <img src="https://github.com/985479861-TXT/txwm/blob/main/img/flex.png"
    width="500px" alt="Screenshot">
</p>

---

## How to switch to it

### 0. Clone the repo 
```console
git clone http://github.com/985479861-TXT/txwm.git
```

### 1. Install the following dependencies
```console
xcb \
xcb-keysyms \
xcb-icccm \
xcb-ewmh \
xcb-util \
xcb-randr \
xcb-cursor \
x11
```

### 2. Install txwm with the built in script
```console
chmod +x ./run.sh
./run.sh install
```

### 3. editing .xinitrc
Just add the following or anything you want.
```.xinitc
exec txwm
```
start with:
```console
startx
```
quit with: Super+Shift+e

---

## Technical overview and more explanation

### Window management
txwm uses a **binary-tree** to tile the windows and skips reparenting to keep it minimal (maybe I'll add it later). It's fast, minimal, and I like it this way.

Windows can be ordered to tile either vertically or horizontally. If not ordered they will stack horizontally by themselves. txwm uses a tree based system so you may see windows branching inside their parents instead of dividing the whole screen.
You can use the python scripts like in i3wm to make txwm dynamic as well.

Any window can still be placed into floating mode by Super+Shift+Space.

### Configuration
txwm uses a custom made parser to access a pre-made file.
```console
#use the run.sh script to edit the config
./run.sh config
```
The config file is made on the first boot of txwm, you may edit it or make it yourself beforehand. The config can be reloaded by Super+Shift+c

The config contains i3wm like syntax with autostart features. You don't need to wory about it as a default one will be created at boot.

Instead of adding lines like "polybar &" inside .xinitrc, you can do them inside config with:
```config
exec polybar &
```

> By default it uses `alacritty` (Super+Enter) and `rofi` (Super+d)
> All of it needs default font files; which are `ttf-dejavu`
> Use picom for animations
> Make a file in 
> txwm doesn't have a built in back-ground system, so you should install `feh` or just vibe with the default black like me.

---

## Code

txwm is written in pure C and is really messy.

The main code is really compact and minimal to serve as a base. It only contains one code file (`txwm.c`) with different sections annotated in it, though it is getting harder to read so I may split it up later.

## Final thoughts

txwm is still really minimalist and based. It lacks many features and is really badly planned (like a 12 yr old you could say). 

So, overall you trying it, providing feedback, or ending up becoming a maintainer would be really helpful.
