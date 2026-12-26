# Dock artwork

Run `python3 wm/icons.py` from the project root to regenerate `wm/icons.h`. The script reads the workspace's eMate 300 ROM with the same one-bit packing rules as `tools/emate.rb`. It checks the bitmap reference and depth, object size, stride and bounds before trimming blank margins and packing two pixels per byte for the WM.

| Button | Visible subject | Newton frame | Bitmap payload | Cropped size |
| --- | --- | --- | --- | --- |
| Preferences | Two checkboxes | 0x4db2f4 | 0x4db118 | 19×19 |
| Terminal | Desktop computer | 0x6aff00 | 0x6aff20 | 25×23 |
| Clock | Alarm clock | 0x4dac80 | 0x4daa1c | 28×23 |
| Calculator | Calculator | 0x4d89e4 | 0x4d87d8 | 17×24 |
| Apps | Open drawer | 0x4dd15c | 0x4dcf48 | 30×19 |

Check the five frame references and one-bit depth with `ruby tools/views.rb 4db2f4 6aff00 4dac80 4d89e4 4dd15c`. Four icons preserve every ink pixel. The computer icon omits the incoming arrow and mirrors the right bezel to fill the interrupted two-column strip at rows 9–11 on the left. The button actions and choice of artwork are X11 adaptations. These static resources alone do not establish their original runtime assignments.
