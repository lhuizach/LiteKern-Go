# Contact sheets of today's screenshots (today-raw/, not in git: 3 MB each) into today/.
cd "$(dirname "$0")"; R=today-raw; S=today
python3 sheet.py $S/sheet-a.png $R/calculator.png $R/clock.png $R/gallery.png $R/camera.png
python3 sheet.py $S/sheet-b.png $R/music.png $R/weather.png $R/r3lay.png $R/task-manager.png
python3 sheet.py $S/sheet-c.png $R/browser.png $R/blocksmith.png $R/brickfit.png $R/snake.png
python3 sheet.py $S/sheet-d.png $R/stackfall.png $R/melon-knife.png $R/traffic-racer.png $R/litesuite.png
python3 sheet.py $S/sheet-e.png $R/files.png $R/settings.png $R/family.png $R/liteconnekt.png $R/class-charts.png
python3 sheet.py $S/sheet-f.png $R/shell-home.png $R/shell-drawer.png $R/shell-edit.png $R/shell-lock.png $R/shell-pin.png $R/shell-powermenu.png $R/shell-controlcentre.png $R/shell-notifications.png
python3 sheet.py $S/sheet-g.png $R/shell-lock-notes.png $R/shell-switcher.png
