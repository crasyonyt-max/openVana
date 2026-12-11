# Start the openVana 27 desktop after login on the first console.
# Boot with "openvana.console" on the kernel command line to stay in the text console.
if [ "$(tty)" = /dev/tty1 ] && [ -z "$WAYLAND_DISPLAY" ] && command -v vanawm >/dev/null &&
   ! grep -qw openvana.console /proc/cmdline; then
    openvana27-session
    echo "openVana 27 desktop closed (log: ~/.local/state/vanawm.log). Type openvana27-session to start it again."
fi
