# SPDX-License-Identifier: GPL-3.0-or-later
# Inside the sandbox: hidden kwin+Xwayland, then the client, with screenshots.
o=/box/out
if [[ -z ${INNER:-} ]]; then
  export INNER=1
  exec dbus-run-session -- kwin_wayland --virtual --width 1280 --height 720 --no-lockscreen --xwayland --exit-with-session "bash /box/scripts/inside.sh" >$o/kwin.log 2>&1
fi
rm -f $o/*.png $o/windows $o/mem; cut -d' ' -f2,3 /proc/mounts >$o/mounts
unset WAYLAND_DISPLAY; export SDL_VIDEO_X11_WMCLASS=rs2client
# The client asks for AI_ADDRCONFIG, which wants an address other than 127.*
[[ ${SINK:-} ]] && { ip addr add 192.0.2.1/32 dev lo; python3 -I /box/scripts/sink.py $o/sink.log 443 43594 80 & }
mapfile -t a </box/args; u=/box/usr; c=($u/bin/rs2client)
[[ $MODE == loader ]] && c=(/box/build/rs3-loader --lib $u/lib/libcrypto.so.1.1 --lib $u/lib/libssl.so.1.1 --sdl $u/lib/libSDL2-2.0.so.0 $LOPTS $u/bin/rs2client)
LD_LIBRARY_PATH=$([[ $MODE == loader ]] && echo $u/lib) "${c[@]}" "${a[@]}" >$o/client.log 2>&1 & p=$!
for ((t = 2; t <= SECS; t += 2)); do sleep 2
  echo "t=$t $(ps -o rss=,nlwp=,time= -p $p)" >>$o/mem
  kill -0 $p 2>/dev/null || { wait $p; echo "client exited $? at $t s" >>$o/mem; break; }
  # The user may be playing: never let a runaway client fill the memory.
  (( $(ps -o rss= -p $p) > 4500000 )) && { echo "stopped: more than 4.5 GB at $t s" >>$o/mem; break; }
  if ((t % 10 == 8)); then
    for w in $(xdotool search --onlyvisible --name . 2>/dev/null); do echo "$t $w $(xdotool getwindowname $w) $(xdotool getwindowgeometry $w | tail -1)"; done >>$o/windows
    id=$(xdotool search --onlyvisible --name . 2>/dev/null | tail -1) # rootless Xwayland: the root window is empty
    [[ $id ]] && import -window $id $o/$(printf %03d $t).png 2>>$o/kwin.log
  fi
done
ps -L -o tid,comm,time -p $p >$o/threads 2>&1
kill $p 2>/dev/null; sleep 1; kill -9 $p 2>/dev/null; sleep .3
