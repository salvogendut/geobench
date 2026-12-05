; Private Agon bootstrap entry, callable from the resident runtime and browser.
AG_WAIT_INPUT equ 3                  ; returns ASCII; Space is a primary click
AG_LOAD_CALC  equ 6                  ; HL = selected absolute path
AG_POLL_HELD  equ 9                  ; inner drag poll, never consumes keys
AG_LOAD_PREVIEW equ 12               ; load the associated preview guest
AG_POINTER_PX equ #18                ; word: address of the pointer's x in pixels
AG_FULLSCREEN equ #1a                ; byte: bit 0 while a guest holds the screen, bit 1 text
AG_CHANGE_VIDEO equ #1b              ; requires all old-mode window layers removed
AG_KEY_LEFT   equ #88                ; fullscreen Left, apart from Backspace (8)
AG_FILES      equ #8800              ; resident MOS adapter jump table
AG_FILEMODE   equ #17ef              ; 0 Calculator, 1 File Manager, 2 picture preview
AG_ICON_ARGS  equ #17f0              ; slot, x (byte columns), y, half
AG_CLICK_TIME equ #17f4              ; MOS centiseconds at the primary press
AG_TEXT_ARGS  equ #17f8              ; y, x (columns), paper, ink, right limit (columns)
AG_DOC_PATH   equ #17fd              ; word: selected absolute MOS path for preview
AG_WM         equ #900               ; resident window placement / save-under services
AG_LINES      equ 240
AG_SYSTEM     equ #a000             ; System menu, clock and saver services
AG_TEXT_FOCUS equ AG_SYSTEM+51
AG_PROBE      equ #3b20             ; resident worker, before #3e00 clipboard
; Key queue: count, read, write, then 8 entries (down, VK, ASCII, mods). MOS's
; keyboard vector fills it as packets arrive (AG_KEY_EVENT, system_entry.s
; keeps the same address); without one, the worker samples MOS's latest.
AG_KEYQ       equ #1d44
AG_KEY_EVENT  equ AG_SYSTEM+147     ; ADL stub given to mos_setkbvector
AG_KEY_OFF    equ AG_SYSTEM+152     ; exit to MOS: clear the vector, then AG_PROBE+9
AG_NOW        equ #17e8             ; low word of the MOS centisecond counter
AG_MOTION     equ #17ea             ; pointer activity serial, including fine nudges
AG_VGA        equ #17eb
AG_WANT_VGA   equ #17e3             ; saved choice; non-Files guests defer the switch
AG_HHI        equ #17e7
AG_YBASE      equ #17ec
AG_MOUSE_Y    equ #17ed             ; physical sprite Y, independent of the guest ABI
AG_STATUS_ROW equ 29                ; runtime substitutes row 59 in VGA mode
