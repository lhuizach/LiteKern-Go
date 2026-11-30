# LiteSuite plan

One app to read, edit and save the files the brother actually meets: text, Word, spreadsheets, PDF and slides. Written 27 Nov 2026. Phases 0 and 1 are on the phone and the owner says they work (27 Nov 2026). Phase 2 (reading Word) is on the phone and the owner says it works (27 Nov 2026). Phase 3 (editing Word) is on the phone and the owner says it all works (27 Nov 2026). Phase 4 (spreadsheets) is on the phone and the owner says it works (30 Nov 2026). The same day the owner reported the open checks as all good: the files work, and small spreadsheets and Word documents are smooth. Large files haven't been tried. Phases 5 and 6 are not started.

## What it covers

| File | Read | Edit and save | Phase |
|---|---|---|---|
| `.txt`, `.md`, `.csv` and other plain text | Yes | Yes | 1 |
| `.docx` | Yes | Text, bold, italic, underline, headings, lists | 2 and 3 |
| `.xlsx` | Yes | Cells and common formulas | 4 |
| `.pdf` | Yes, if the engine works on the phone | No | 5 |
| `.pptx` | Roughly (text and pictures, not exact layout) | No | 6 |
| `.doc`, `.xls`, `.ppt` | No: LiteSuite says it can't open them | No | not planned |

Pictures stay in Files and Gallery. Music stays in Music.

## Assumptions to confirm with the owner

These weren't answered, so the order assumes them:

- **He mostly needs Word documents** (homework). If it's spreadsheets or PDFs, move that phase up.
- **Files get onto the phone from a PC** at first. The Browser has no downloads and R3lay saves no attachments, so each of those would be its own job. Over the USB cable, copy them into the phone's **Send to LiteSuite** folder. `tools/push-doc.sh` (from phase 1, like `push-music.sh`) sends them over ssh.

## Rules for the whole app

1. **Never damage a file.** LiteSuite changes only what the user edited. The first save of a file it didn't create goes to a copy (`Name (edited).docx`); after that it saves to the copy. The disk code (`fat_write`) already writes the new contents apart and only then points the file at them, so a flat battery can't leave half a file.
2. **Never lose a character.** Text is held as Unicode (UTF-8) inside the app and converted only to draw it. A character the font can't show is drawn as a placeholder box, but is saved exactly as it was.
3. **Say what isn't shown.** If a document has something LiteSuite can't display (a chart, a text box), it shows a labelled grey block there, and saving keeps the original.
4. **Stay small.** 2 GB of RAM: each type has a size limit, and LiteSuite says so when a file is over it. Today it's 30 MB for Word files (mostly their pictures) and 10 MB for the rest, spreadsheets included. These haven't been measured on the phone.
5. **Waits use `k86_loading()`**, the system's one loading animation.

## Look

The same style as the new Files app: no shell header bar (`"bare": 1`), a bar of its own with a large title and a round back button.

- **Home:** four buttons (New document, New spreadsheet, New text file, Open from Files) and the recent files.
- **Viewer:** the document, scrolled by dragging, pinch to zoom later. An Edit button.
- **Editor:** tap to place the cursor, the system keyboard, one row of tools above it (bold, italic, underline, heading, list, undo). Save in the top bar; Back asks before throwing changes away.

## Opening from Files

Built in phase 1. Before it, Files had its own small text viewer (up to 64 KB); that has been removed, and its picture viewer stays.

- A tap on a supported file in Files opens it in LiteSuite. Each phase adds its types to the list.
- It uses `k86_open_with("LiteSuite", volume, folder, name)`. The shell keeps the request; LiteSuite reads it with `k86_take_open()` when it starts, and gets an event if it's already open.
- If LiteSuite has unsaved changes, it asks before switching to the new file.
- Back from a file opened this way returns to Files.

## Phases

Each phase ends with PC tests passing, then a push to the phone with the owner's yes.

### 0. French characters

The fonts hold Latin-1 plus 4 extra symbols. Latin-1 already has é è ê ç à and the rest of the usual accents, and the keyboard offers them on a long press. Missing and needed: **œ Œ Ÿ € ’ ‘ “ ” – — •**.

- Add them to the font tool (`tools/font-rasterize.py`, `EXTRA`) and `TEXT_EXTRA` in `kernel/text.h`.
- A small UTF-8 to display-bytes converter with the placeholder for anything else.
- Add œ and € to the keyboard's long-press choices.

### 1. The app, text files, and Files integration

- `apps/litesuite`: home, recent files, viewer, editor, undo, save.
- `.txt`, `.md`, `.csv` as plain text. Keeps the file's line endings and encoding.
- `k86_open_with` and the Files change.
- `tools/push-doc.sh`.
- Check first: whether the keyboard and the app can give a comfortable multi-line editor (cursor placement, scrolling above the keyboard). This is the biggest new piece of this phase.

### 2. Read Word documents

- A `.docx` is a zip of XML files. We already have inflate and deflate (`kernel/inflate.c`, `kernel/deflate.c`); we need a zip reader and a small XML reader of our own.
- Show paragraphs, headings, bold, italic, underline, sizes, alignment, lists, simple tables and pictures (`apps/files/image.c` already decodes PNG and JPEG).
- Needs italic and extra sizes in the fonts.

### 3. Edit and save Word documents

- Only `word/document.xml` is rewritten. Every other part of the zip is copied unchanged.
- Paragraphs the user didn't touch are copied byte for byte. A changed paragraph keeps its paragraph settings, and its text is written back with bold, italic and underline.
- A paragraph holding something LiteSuite can't edit (a picture, a field, tracked changes) is read-only.
- New blank documents.
- **Done when** saved files open cleanly in Word or LibreOffice on a PC, with the untouched parts unchanged. The PC tests compare the zip parts; opening in Word is a check by the owner.

### 4. Spreadsheets

- A grid with sheet tabs; tap a cell, type in a bar at the bottom.
- Numbers, text, percentages, dates.
- Formulas: `+ - * /`, brackets, `SUM`, `AVERAGE`, `MIN`, `MAX`, `COUNT`, `IF`. A formula it can't work out keeps the value the file had and is never rewritten.
- Same save rule: change only the edited cells.

### 5. PDF reading

- Borrow an engine (MuPDF or Poppler) in the Alpine sandbox, driven by a helper like `lkx-gld` or `lkx-webd`: the app asks for a page and gets pixels back.
- **Unverified.** First step is a trial on the phone: is it packaged for this Alpine, how long does a page take, how much memory. Stop and report if it's too slow.
- The helper lives in the extras area, so it doesn't make the system image bigger.
- **Packages (checked 30 Nov 2026 on pkgs.alpinelinux.org, Alpine 3.21 aarch64):** both engines are there. MuPDF 1.24.10 (community, AGPL-3.0-or-later; `mupdf-tools` plus `mupdf-libs`, 31.8 MiB download, 45.8 MiB installed). Poppler 24.02.0 (main, GPL-2.0-or-later; `poppler` and `poppler-utils` are about 1.2 MiB to download, not counting their dependencies; some may already be in the sandbox for the browser).
- **Trial:** `bash phone/sandbox/pdf-trial.sh --install FILE.pdf` (`--install` needs the owner's yes) prints each engine's time and peak memory for a few pages at 720 px wide. Each run opens the file afresh, so a helper that keeps it open should be no slower per page, but that isn't measured. Use real school PDFs: one mostly text, one with pictures or scans.
- **First trial result (30 Nov 2026, over Wi-Fi; both engines are now installed in the phone's sandbox).** A made-up 5-page, 2.6 MB test PDF, one run a page, drawn 720 px wide:

  | Page | MuPDF | Poppler |
  |---|---|---|
  | 1, text | 0.19 s, 9 MB | 0.31 s, 13 MB |
  | 2, 1,500 long curves (a stress test) and a little text | 7.63 s, 9 MB | 10.18 s, 14 MB |
  | 3, full-page grey image, 200 dpi | 0.29 s, 13 MB | 0.90 s, 14 MB |
  | 5, text and a smaller image | 0.29 s, 13 MB | 0.90 s, 14 MB |

  (Memory is each run's peak.) MuPDF was faster on every page; pages 2 and 5 were looked at and drawn correctly (MuPDF only). **No real PDF has been tried:** this one has no embedded fonts, JPEG or fax-style scans, transparency or large page count. MuPDF is the likely choice.
- **Viewer built and working on the phone (30 Nov 2026):** first pushed over ssh, where the owner says the made-up test PDF works well; written in the system image the same day, and the owner says it works after a restart. No real PDF has been reported tried. `pdf.c` runs `mutool` once for each page through `/extras/enter.sh` (no long-running helper: the trial's times include opening the file, and LiteSuite links to nothing of MuPDF's). The PDF and the page's picture are copies in `/dev/shm`, removed on closing. One page at a time at the screen's width: Prev, Next, a swipe sideways to turn the page, **Zoom** (twice the width, drag to move), the loading ring while drawing, 60 s at most a page. 30 MB a file. A password-protected or damaged file says it can't be opened. No pinch zoom, text search or links. Files opens `.pdf` in LiteSuite.
- Checked: `tests/litesuite/pdf_test.c` (66 checks with the compiler's memory checks) and a run through the screens on the PC, both with a stand-in for `mutool` (`fake-mutool.py`). On the phone, only the exact `mutool` commands were run (the test PDF: 5 pages counted, page 1 drawn at 720 and 1440 wide), and the phone build compiles. The viewer's run there is the owner's check above.
- `mutool` is in the extras area, added by hand with `apk add mupdf-tools` (done on this phone). A newly made extras area won't have it: LiteSuite then says PDF reading isn't set up. Poppler (`poppler-utils`) is also still installed from the trial and isn't used.

### 6. Slides

- One slide per screen, swipe between them: text boxes and pictures roughly in place. No animations, no exact layout.

## What phase 1 found

- **File names are plain ASCII only** on the phone's disk (`fat_bad_name` in `kernel/fat32.c`). LiteSuite takes the accents off names ("œuvres à lire" becomes "oeuvres a lire"); the text inside keeps every character. Accented names would need the disk code to handle Unicode long names.
- A 10 MB text file (260,000 screen lines) opens in about 0.3 s on the PC. Not measured on the phone.
- Unsaved changes are lost if the phone is turned off or runs flat while editing: there is no autosave. Closing the app keeps them as "Name (unsaved).txt".
- Getting a file back to the PC wasn't built in phase 1 (`push-doc.sh` only sends). Since 27 Nov 2026 it can be copied from the **Phone** folder over USB (refused while a phone with a PIN is locked).

## What phase 2 does

- `zip.c`, `xml.c` (our own), `docx.c` (the document: styles and what they're based on, lists and their numbers, tables with merged cells, footnotes, text boxes, tracked changes shown as accepted), `page.c` (layout and drawing).
- It's shown as one long page the width of the screen on white paper, not as Word's A4 pages, so line and page breaks differ from the PC. A page break the writer put in is a thin line.
- Fonts: LiteKern's own, whatever the document asked for (`assets/fonts/doc-font.*`: regular, bold, italic, bold italic, shrunk to the size wanted; sizes are held to 20 to 64 px).
- Not shown, each with a grey block saying so: charts, diagrams, drawings, equations, EMF/WMF pictures, tables inside table cells. **Not shown and not said:** headers, footers, page numbers, comments, columns, text wrapping around pictures.
- Limits: 30 MB a file; a very long one is cut off with a note (2 million characters).
- Tests: `bash tests/litesuite/test.sh` reads samples made by `tests/litesuite/make-docx.py` and 7,500 damaged copies, with the compiler's memory checks. The owner's check of real files passed (30 Nov 2026).

## What phase 3 does

- `dxedit.c` changes the document; `docx.c` remembers where each paragraph sits in the original `word/document.xml`. Saving puts only the changed paragraphs into the original XML, copies every other part of the zip as it was, then reads the new file back and writes nothing if its text doesn't match.
- Type, delete, split and join paragraphs; bold, italic, underline; Text, Heading 1, Heading 2; bullets and numbers; undo and redo (200 steps); new blank documents (A4). A missing heading style or list definition is added.
- Hold on a word to pick it, then drag for more. **A selection stays inside one paragraph.** No copy and paste, no font, size or colour changes.
- Locked paragraphs ("LiteSuite can't change this part."): pictures, footnotes, fields, tracked changes, page breaks, hidden text, comments, text boxes, equations. Anything LiteSuite couldn't write back exactly is locked. Table cells with ordinary text can be edited.
- In a changed paragraph, Word's spell-check marks and revision numbers are dropped. Links and bookmarks are kept.
- A document too long to show in full can't be edited.
- Tests: `edit_test.c` (with the compiler's memory checks: random editing, damaged files, layout compared pixel for pixel with a fresh one) and `check-docx.py`, a second reader. The owner's check on 30 Nov 2026 passed, which meets the "done when" line above. On the phone, small documents are smooth; large ones haven't been tried.

## What phase 4 does

- `xlsx.c` reads and writes the file, `formula.c` works formulas out, `xlfmt.c` shows numbers, dates, percentages and money, `sheetui.c` is the grid. Each sheet's XML is kept; saving writes anew only the cells that changed (and formulas whose answer moved), takes out `calcChain.xml`, asks Excel to work everything out again when it opens (`fullCalcOnLoad`), reads the new file back and writes nothing if a cell differs.
- Tap **Edit**, tap a cell, type; Enter goes down, the tick stays. Tapping the picked cell again (or the bar) changes what's there. While typing a formula, tapping a cell puts its name in (another sheet's too). A row of buttons above the keyboard has `= + - x / ( ) :` and SUM (the phone's keyboard has no `*`). Del on a cell that isn't being typed in empties it. Undo and redo (200 steps).
- Typed: numbers (a dot for decimals, commas for thousands), `50%`, dates as day/month/year, times, TRUE and FALSE; `'` first keeps text as text.
- Formulas: `+ - * / ^ & %`, comparisons, brackets, cells, ranges, whole columns and rows, other sheets; SUM, AVERAGE, MIN, MAX, COUNT, COUNTA, IF, AND, OR, NOT, ROUND, ABS, INT, SQRT. English names only. Any other formula in a file shows the file's own answer, says so in the bar, and is never rewritten; typing one is refused, as is a formula that needs its own answer.
- **Not done:** inserting or deleting rows and columns, copy and paste, fill down, changing how cells look, adding sheets, frozen headings, row heights, wrapped text, theme colours, borders, filters. Hidden rows are shown. Charts and pictures aren't shown (it says so). Array formulas and data tables are locked.
- Limits: 10 MB, 200,000 cells.
- Tests: `sheet_test.c` (with the compiler's memory checks: formulas, formats, typing, saving samples from `make-xlsx.py`, random editing, 3,000 damaged files, the screen hammered with random taps) and `check-xlsx.py`, a second reader. The owner's check of real files passed (30 Nov 2026). On the phone, small spreadsheets are smooth; large ones haven't been tried.

## Testing

- Sample files for each type are made by a script in `tests/`, including awkward ones: French text, curly quotes, tables, pictures, a broken zip, a huge file.
- Open and save without changes must give back the same content.
- A damaged or hostile file must show an error, never crash. The readers check every length and offset.

## The name

"LiteSuite" stays unless the brother dislikes it. *Suite bureautique* is the normal French term for an office package. Spare names: LiteDesk, LiteBureau.

## Not planned

Printing, real-time sharing, comments and tracked-change editing, macros, old binary Office formats, PDF editing.
