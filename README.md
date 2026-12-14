# Lily58 + narfpad keymap

The full interactive diagram: https://claude.ai/artifact/S36vEjCauzSyqkC1tf5Nos

Firmware: [Actions](../../actions) → the latest green run → **firmware** zip. The left half
holds the keymap, so key changes only need `lily58_left …` flashed.

## Base
The 3 buttons under the left screen are left / middle / right click on every layer.
Right half: PIM447 trackball **or** TPS43 trackpad (swap with the half switched off).
Trackpad: tap = left click, two-finger tap = right click, finger held still ~0.5 s then
move = drag, two fingers = scroll, quick one-finger flick right / left = back / forward.
![Base layer](docs/keymap/base.png)

## Function (hold Fn)
Fn + A / S / D = left / middle / right click, Fn + F held = scroll, Fn + G = mouse lock,
Fn + V = precision, Fn + N M , . = trackball speed / acceleration, Fn + Paste = narfpad vertical.
Fn + Ctrl + Shift + Bksp clears **all** computer pairings (Fn + Bksp alone is a normal Backspace; the halves and narfpad stay connected).
![Function layer](docs/keymap/fn.png)

## Mouse lock (Fn + G)
A S D click, F held scrolls, V precision, N M , . speed / acceleration, all without Fn.
Trackball purple, screen shows the mouse panel. G again to go back to typing.
![Mouse lock layer](docs/keymap/mouse.png)

## Scroll (hold Fn + F, or F in mouse lock)
![Scroll layer](docs/keymap/scroll.png)

## Narfpad vertical (Fn + Paste)
For the narfpad turned with the knob at the top left. Remembered across restarts.
![Narfpad vertical](docs/keymap/narfv.png)

## Precision (Fn + V)
Trackball at a quarter speed, LED green.
![Precision layer](docs/keymap/prec.png)
