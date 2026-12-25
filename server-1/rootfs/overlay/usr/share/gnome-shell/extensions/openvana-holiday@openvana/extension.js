// openVana Server: the holiday background of the login screen. Everything is in
// stylesheet.css, which GNOME Shell loads while the extension is enabled; vana-holiday
// enables it for the login screen from 1 December 2026 to 6 January 2027.
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';

export default class OpenVanaHoliday extends Extension {
    enable() {}
    disable() {}
}
