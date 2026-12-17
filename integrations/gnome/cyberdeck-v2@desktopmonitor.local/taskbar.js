// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Cyberdeck v2 contributors
// Original native GNOME adapter. No third-party dock implementation is copied.
/*
MIT License

Copyright (c) 2026 Cyberdeck v2 contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

This license also covers the original stylesheet.css and hologram.svg in this
extension package. GNOME Shell and distribution icons remain separately supplied.
*/
import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import St from 'gi://St';
import * as AppFavorites from 'resource:///org/gnome/shell/ui/appFavorites.js';
import * as Config from 'resource:///org/gnome/shell/misc/config.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

const EXTENSION_UUID = 'cyberdeck-v2@desktopmonitor.local';
const KNOWN_DOCKS = Object.freeze([
    'ubuntu-dock@ubuntu.com',
    'dash-to-dock@micxgx.gmail.com',
    'dash-to-panel@jderose9.github.com',
]);
const TOPBAR_CLASS = 'cyberdeck-v2-topbar';
const MAX_JSON_BYTES = 16384;
const ENABLED = 1;

function isObject(value) {
    return value !== null && typeof value === 'object' && !Array.isArray(value);
}

export class TaskbarController {
    constructor(extensionPath) {
        this._extensionPath = extensionPath;
        this._directory = GLib.build_filenamev([GLib.get_user_config_dir(), 'desktop-monitor-v2']);
        this._prefPath = GLib.build_filenamev([this._directory, 'gnome-taskbar.json']);
        this._ledgerPath = GLib.build_filenamev([this._directory, 'gnome-taskbar-docks.json']);
        this._enabled = false;
        this._prefEnabled = false;
        this._blocked = false;
        this._state = 'inactive';
        this._error = '';
        this._bar = null;
        this._chrome = null;
        this._chromeAdded = false;
        this._reserved = null;
        this._ownedDocks = [];
        this._signals = [];
        this._monitor = null;
        this._monitorSignal = 0;
        this._idleId = 0;
        this._retryId = 0;
        this._retryCount = 0;
        this._needsReload = false;
        this._buttons = new Map();
        this._order = [];
        this._scrollView = null;
        this._topbarStyled = false;
        this._generation = 0;
        this._shuttingDown = false;
    }

    enable() {
        if (this._enabled || this._shuttingDown) return;
        this._enabled = true;
        ++this._generation;
        try {
            const major = Number.parseInt(Config.PACKAGE_VERSION.split('.')[0], 10);
            if (major < 46 || major > 50 || !Number.isInteger(major))
                throw new Error('The native taskbar supports GNOME Shell 46–50.');
            if (!Main.layoutManager || typeof Main.layoutManager.addChrome !== 'function'
                || typeof Main.layoutManager.removeChrome !== 'function'
                || typeof Main.overview.showApps !== 'function')
                throw new Error('GNOME does not provide the supported native taskbar APIs.');
            this._appSystem = Shell.AppSystem.get_default();
            this._tracker = Shell.WindowTracker.get_default();
            this._favorites = AppFavorites.getAppFavorites();
            // LayoutManager destroys uiGroup in its early shutdown handler.
            // Later Shell handlers may run a nested main loop, so waiting for
            // our own global.shutdown callback would leave queued work able to
            // touch disposed actors. Clutter emits destroy before its children.
            this._connect(Main.layoutManager.uiGroup, 'destroy', () => this._shutdown());
            this._connect(global, 'shutdown', () => this._shutdown());
            this._connect(this._favorites, 'changed', () => this._queueUpdate());
            this._connect(this._appSystem, 'app-state-changed', () => this._queueUpdate());
            this._connect(this._appSystem, 'installed-changed', () => this._queueUpdate());
            this._connect(this._tracker, 'tracked-windows-changed', () => this._queueUpdate());
            this._connect(this._tracker, 'notify::focus-app', () => this._queueUpdate());
            this._connect(Main.layoutManager, 'monitors-changed', () => this._queueUpdate());
            this._connect(global.display, 'in-fullscreen-changed', () => this._queueUpdate());
            this._connect(Main.overview, 'showing', () => this._syncVisibility());
            this._connect(Main.overview, 'hidden', () => { this._syncVisibility(); this._queueUpdate(); });
            this._connect(Main.sessionMode, 'updated', () => this._syncVisibility());
            this._connect(St.ThemeContext.get_for_stage(global.stage), 'changed', () => this._queueUpdate());
            this._connect(Main.extensionManager, 'extension-state-changed', (_manager, extension) => {
                if (!extension || !KNOWN_DOCKS.includes(extension.uuid)) return;
                // A dock enabled later must never overlap our taskbar.
                if (this._prefEnabled && this._conflicts()) this._removeBar();
                this._queueUpdate();
            });
            // Let the native extension manager finish its enable/rebase stack
            // before changing another extension's desired state.
            this._queueUpdate(true);
        } catch (error) {
            this._fail(error);
        }
    }

    disable(temporary = false) {
        if (this._shuttingDown) return;
        this._enabled = false;
        ++this._generation;
        this._blocked = true;
        this._removeSource('_idleId');
        this._removeSource('_retryId');
        this._removeBar();
        for (const [object, id] of this._signals) object.disconnect(id);
        this._signals = [];
        this._cancelMonitor();
        if (temporary) {
            this._state = 'inactive';
            return; // Native extension rebasing immediately calls enable again.
        }
        try {
            this._restoreDocks();
            this._state = 'inactive';
            this._error = '';
        } catch (error) {
            this._state = 'error';
            this._error = error.message;
        }
    }

    reload() {
        if (!this._enabled) return false;
        this._blocked = false;
        this._retryCount = 0;
        this._removeSource('_retryId');
        try {
            this._watchPreferences();
            const prefs = this._readJson(this._prefPath);
            if (prefs !== null && (!isObject(prefs) || Object.keys(prefs).length !== 2
                || prefs.schemaVersion !== 1 || typeof prefs.enabled !== 'boolean'))
                throw new Error('Taskbar preferences must contain only schemaVersion:1 and enabled:boolean.');
            this._prefEnabled = prefs !== null && prefs.enabled;
            this._ownedDocks = this._readLedger();
            this._error = '';
            this._reconcile();
            return this._state !== 'error'; // Accepted; native dock transitions may still be settling.
        } catch (error) {
            this._fail(error);
            return false;
        }
    }

    getStatus() {
        let workarea = null;
        const monitor = this._shuttingDown ? null : Main.layoutManager?.primaryMonitor;
        if (monitor) {
            const area = Main.layoutManager.getWorkAreaForMonitor(monitor.index);
            if (area) workarea = {monitor: monitor.index, x: area.x, y: area.y, width: area.width, height: area.height};
        }
        return {
            apiVersion: 1,
            state: this._state,
            enabled: this._bar !== null,
            prefEnabled: this._prefEnabled,
            actorCount: this._bar === null ? 0 : 1,
            reserved: this._reserved,
            workarea,
            ownedDockUUIDs: [...this._ownedDocks],
            error: this._error,
        };
    }

    _connect(object, signal, callback) {
        this._signals.push([object, object.connect(signal, callback)]);
    }

    _shutdown() {
        if (this._shuttingDown) return;
        this._shuttingDown = true;
        this._enabled = false;
        this._blocked = true;
        ++this._generation;
        this._removeSource('_idleId');
        this._removeSource('_retryId');
        this._needsReload = false;
        for (const [object, id] of this._signals) object.disconnect(id);
        this._signals = [];
        this._cancelMonitor();
        // The Shell owns actor destruction now. Do not call actor methods or
        // enable other extensions while its UI hierarchy is being dismantled.
        // Keep the private dock ledger for the next login/recovery operation.
        this._chrome = null;
        this._bar = null;
        this._appsBox = null;
        this._scrollView = null;
        this._chromeAdded = false;
        this._topbarStyled = false;
        this._reserved = null;
        this._buttons.clear();
        this._order = [];
        this._state = 'inactive';
    }

    _removeSource(name) {
        if (this[name]) GLib.source_remove(this[name]);
        this[name] = 0;
    }

    _readJson(path) {
        this._checkDirectory();
        const file = Gio.File.new_for_path(path);
        let info;
        try {
            info = file.query_info('standard::type,standard::is-symlink,standard::size,unix::uid,unix::mode',
                Gio.FileQueryInfoFlags.NOFOLLOW_SYMLINKS, null);
        } catch (error) {
            if (error.matches?.(Gio.io_error_quark(), Gio.IOErrorEnum.NOT_FOUND)) return null;
            throw error;
        }
        const uid = new Gio.Credentials().get_unix_user();
        if (info.get_file_type() !== Gio.FileType.REGULAR || info.get_is_symlink()
            || info.get_size() > MAX_JSON_BYTES || info.get_attribute_uint32('unix::uid') !== uid
            || (info.get_attribute_uint32('unix::mode') & 0o777) !== 0o600)
            throw new Error('Taskbar settings and recovery files must be small, private, current-user regular files.');
        const [ok, bytes] = file.load_contents(null);
        if (!ok || bytes.length > MAX_JSON_BYTES) throw new Error('Cannot read bounded taskbar settings.');
        return JSON.parse(new TextDecoder('utf-8', {fatal: true}).decode(bytes));
    }

    _checkDirectory() {
        const directory = Gio.File.new_for_path(this._directory);
        let info;
        try {
            info = directory.query_info('standard::type,standard::is-symlink,unix::uid',
                Gio.FileQueryInfoFlags.NOFOLLOW_SYMLINKS, null);
        } catch (error) {
            if (error.matches?.(Gio.io_error_quark(), Gio.IOErrorEnum.NOT_FOUND)) return;
            throw error;
        }
        if (info.get_file_type() !== Gio.FileType.DIRECTORY || info.get_is_symlink()
            || info.get_attribute_uint32('unix::uid') !== new Gio.Credentials().get_unix_user())
            throw new Error('The taskbar configuration directory must be a current-user directory, not a symlink.');
    }

    _readLedger() {
        const ledger = this._readJson(this._ledgerPath);
        if (ledger === null) return [];
        if (!isObject(ledger) || Object.keys(ledger).length !== 3 || ledger.schemaVersion !== 1
            || ledger.extensionUuid !== EXTENSION_UUID || !Array.isArray(ledger.disabledDocks)
            || ledger.disabledDocks.some(uuid => !KNOWN_DOCKS.includes(uuid))
            || new Set(ledger.disabledDocks).size !== ledger.disabledDocks.length)
            throw new Error('The taskbar dock recovery ledger is not recognized; it was preserved.');
        return [...ledger.disabledDocks];
    }

    _writeLedger(uuids) {
        // Validate any existing file before modifying or deleting our ledger.
        this._readLedger();
        const file = Gio.File.new_for_path(this._ledgerPath);
        if (!uuids.length) {
            if (file.query_exists(null) && !file.delete(null))
                throw new Error('Cannot retire the private taskbar dock recovery ledger.');
            this._ownedDocks = [];
            return;
        }
        if (GLib.mkdir_with_parents(this._directory, 0o700) !== 0)
            throw new Error('Cannot create the private taskbar configuration directory.');
        const directory = Gio.File.new_for_path(this._directory);
        const info = directory.query_info('standard::type,standard::is-symlink,unix::uid',
            Gio.FileQueryInfoFlags.NOFOLLOW_SYMLINKS, null);
        if (info.get_file_type() !== Gio.FileType.DIRECTORY || info.get_is_symlink()
            || info.get_attribute_uint32('unix::uid') !== new Gio.Credentials().get_unix_user())
            throw new Error('The taskbar configuration directory must belong to the current user.');
        const bytes = new TextEncoder().encode(JSON.stringify({schemaVersion: 1,
            extensionUuid: EXTENSION_UUID, disabledDocks: uuids}));
        const [ok] = file.replace_contents(bytes, null, false,
            Gio.FileCreateFlags.PRIVATE | Gio.FileCreateFlags.REPLACE_DESTINATION, null);
        if (!ok) throw new Error('Cannot atomically record dock ownership before changing the dock.');
        this._ownedDocks = [...uuids];
    }

    _cancelMonitor() {
        if (this._monitor) {
            if (this._monitorSignal) this._monitor.disconnect(this._monitorSignal);
            this._monitor.cancel();
        }
        this._monitorSignal = 0;
        this._monitor = null;
    }

    _watchPreferences() {
        this._cancelMonitor();
        this._checkDirectory();
        const path = Gio.File.new_for_path(this._directory).query_exists(null)
            ? this._directory : GLib.get_user_config_dir();
        const file = Gio.File.new_for_path(path);
        if (!file.query_exists(null)) return;
        this._monitor = file.monitor_directory(Gio.FileMonitorFlags.WATCH_MOVES, null);
        this._monitorSignal = this._monitor.connect('changed', () => this._queueUpdate(true));
    }

    _queueUpdate(reload = false) {
        if (!this._enabled || (this._blocked && !reload)) return;
        this._needsReload = this._needsReload || reload;
        if (this._idleId) return;
        this._idleId = GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
            this._idleId = 0;
            const readPrefs = this._needsReload;
            this._needsReload = false;
            if (!this._enabled || (this._blocked && !readPrefs)) return GLib.SOURCE_REMOVE;
            if (readPrefs) this.reload();
            else {
                try { this._reconcile(); }
                catch (error) { this._fail(error); }
            }
            return GLib.SOURCE_REMOVE;
        });
    }

    _conflicts() {
        return KNOWN_DOCKS.some(uuid => {
            const extension = Main.extensionManager.lookup(uuid);
            return extension && (extension.enabled === true || extension.state === ENABLED);
        });
    }

    _suppressDocks() {
        const generation = this._generation;
        for (const uuid of KNOWN_DOCKS) {
            const extension = Main.extensionManager.lookup(uuid);
            if (!extension || (extension.enabled !== true && extension.state !== ENABLED)) continue;
            if (extension.canChange === false) throw new Error('An active dock is locked by GNOME policy.');
            if (!this._ownedDocks.includes(uuid)) this._writeLedger([...this._ownedDocks, uuid]);
            const accepted = Main.extensionManager.disableExtension(uuid);
            if (!this._enabled || generation !== this._generation) return null;
            if (!accepted) throw new Error('GNOME did not accept disabling the conflicting dock.');
        }
        return !this._conflicts();
    }

    _restoreDocks() {
        const recorded = this._readLedger();
        const remaining = [];
        for (const uuid of recorded) {
            const extension = Main.extensionManager.lookup(uuid);
            if (!extension || extension.enabled === true) continue;
            if (extension.canChange === false || !Main.extensionManager.enableExtension(uuid)) remaining.push(uuid);
        }
        this._writeLedger(remaining);
        if (remaining.length) throw new Error('Some owned docks could not be restored; the private ledger was retained.');
    }

    _reconcile() {
        if (!this._enabled) return;
        if (!this._prefEnabled) {
            this._removeSource('_retryId');
            this._removeBar();
            this._restoreDocks();
            this._state = 'inactive';
            this._error = '';
            return;
        }
        const settled = this._suppressDocks();
        if (settled === null) return; // A native rebase replaced this lifecycle.
        if (!settled) {
            this._removeBar();
            this._state = 'waiting-for-docks';
            if (!this._retryId) {
                if (++this._retryCount > 15) throw new Error('GNOME did not finish disabling the conflicting dock.');
                this._retryId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 100, () => {
                    this._retryId = 0;
                    this._queueUpdate();
                    return GLib.SOURCE_REMOVE;
                });
            }
            return;
        }
        this._removeSource('_retryId');
        this._retryCount = 0;
        if (!Main.layoutManager.primaryMonitor) {
            this._removeBar();
            this._state = 'waiting-for-docks';
            return;
        }
        if (!this._bar) this._createBar();
        this._refreshApps();
        this._positionBar();
        this._syncVisibility();
        this._state = 'active';
        this._error = '';
    }

    _windows(app) {
        return app.get_windows().filter(window => !window.is_skip_taskbar()
            && [Meta.WindowType.NORMAL, Meta.WindowType.DIALOG, Meta.WindowType.MODAL_DIALOG].includes(window.get_window_type()));
    }

    _collectApps() {
        const apps = new Map();
        for (const app of this._favorites.getFavorites()) apps.set(app.get_id(), app);
        const running = new Map();
        for (const app of this._appSystem.get_running())
            if (this._windows(app).length) running.set(app.get_id(), app);
        // Preserve already-present running buttons when native MRU order changes.
        // Favorite ordering still follows the user's current GNOME preference.
        for (const id of this._order)
            if (!apps.has(id) && running.has(id)) apps.set(id, running.get(id));
        for (const [id, app] of running)
            if (!apps.has(id)) apps.set(id, app);
        return [...apps.values()];
    }

    _createBar() {
        const bar = new St.BoxLayout({style_class: 'cyberdeck-v2-taskbar', reactive: true, x_expand: true, y_expand: true});
        this._bar = bar;
        this._chrome = new St.Widget({style_class: 'cyberdeck-v2-taskbar-chrome',
            layout_manager: new Clutter.BinLayout()});
        this._chrome.add_child(bar);
        const launcher = new St.Button({style_class: 'cyberdeck-v2-taskbar-launcher',
            can_focus: true, reactive: true, track_hover: true, accessible_name: 'Show Applications',
            child: new St.Icon({icon_name: 'view-app-grid-symbolic', icon_size: 24})});
        launcher.connect('clicked', () => Main.overview.showApps());
        bar.add_child(launcher);
        this._appsBox = new St.BoxLayout({style_class: 'cyberdeck-v2-taskbar-apps'});
        const scroll = new St.ScrollView({style_class: 'cyberdeck-v2-taskbar-scroll', x_expand: true,
            overlay_scrollbars: true, hscrollbar_policy: St.PolicyType.AUTOMATIC, vscrollbar_policy: St.PolicyType.NEVER});
        this._scrollView = scroll;
        scroll.connect('scroll-event', (_actor, event) => this._onAppsScroll(event));
        scroll.set_child(this._appsBox);
        bar.add_child(scroll);
        Main.layoutManager.addChrome(this._chrome, {affectsStruts: true, trackFullscreen: true});
        this._chromeAdded = true;
        if (Main.panel && typeof Main.panel.add_style_class_name === 'function') {
            Main.panel.add_style_class_name(TOPBAR_CLASS);
            this._topbarStyled = true;
        }
    }

    _refreshApps() {
        const apps = this._collectApps();
        const ids = apps.map(app => app.get_id());
        const keep = new Set(ids);
        for (const [id, entry] of this._buttons) {
            if (!keep.has(id)) {
                entry.button.destroy();
                this._buttons.delete(id);
            }
        }
        const focused = this._tracker.focus_app?.get_id();
        for (const app of apps) {
            const id = app.get_id();
            let entry = this._buttons.get(id);
            if (!entry) {
                const button = new St.Button({style_class: 'cyberdeck-v2-taskbar-app',
                    can_focus: true, reactive: true, track_hover: true});
                entry = {button, app: null};
                button.connect('key-focus-in', () => this._revealButton(button));
                button.connect('clicked', () => {
                    try { entry.app.activate(); }
                    catch (error) { console.error('Cyberdeck application activation failed', error); }
                });
                this._appsBox.add_child(button);
                this._buttons.set(id, entry);
            }
            if (entry.app !== app) {
                const old = entry.button.get_child();
                if (old) old.destroy();
                entry.button.set_child(app.create_icon_texture(24));
                entry.app = app;
            }
            entry.button.accessible_name = app.get_name();
            for (const [name, value] of [['cyberdeck-v2-running', this._windows(app).length > 0], ['cyberdeck-v2-focused', id === focused]]) {
                if (value) entry.button.add_style_class_name(name);
                else entry.button.remove_style_class_name(name);
            }
        }
        if (ids.length !== this._order.length || ids.some((id, i) => id !== this._order[i])) {
            let previous = null;
            for (const id of ids) {
                const button = this._buttons.get(id).button;
                if (previous) this._appsBox.set_child_above_sibling(button, previous);
                else this._appsBox.set_child_below_sibling(button, null);
                previous = button;
            }
            this._order = ids;
        }
    }

    _setHorizontal(value) {
        const adjustment = this._scrollView?.hadjustment;
        if (!adjustment || ![value, adjustment.lower, adjustment.upper, adjustment.page_size].every(Number.isFinite))
            return false;
        const maximum = Math.max(adjustment.lower, adjustment.upper - adjustment.page_size);
        const clamped = Math.max(adjustment.lower, Math.min(maximum, value));
        if (clamped === adjustment.value) return false;
        adjustment.value = clamped;
        return true;
    }

    _onAppsScroll(event) {
        if (event.get_flags() & Clutter.EventFlags.POINTER_EMULATED) return Clutter.EVENT_PROPAGATE;
        const adjustment = this._scrollView?.hadjustment;
        if (!adjustment || adjustment.upper - adjustment.page_size <= adjustment.lower)
            return Clutter.EVENT_PROPAGATE;
        let delta = 0;
        const direction = event.get_scroll_direction();
        if (direction === Clutter.ScrollDirection.UP) delta = -1;
        else if (direction === Clutter.ScrollDirection.DOWN) delta = 1;
        else if (direction === Clutter.ScrollDirection.SMOOTH) {
            const [dx, dy] = event.get_scroll_delta();
            // Native horizontal touchpad/tilt events retain St's RTL handling.
            if (Math.abs(dy) > Math.abs(dx)) delta = dy;
        }
        if (!Number.isFinite(delta) || delta === 0) return Clutter.EVENT_PROPAGATE;
        const scale = St.ThemeContext.get_for_stage(global.stage).scale_factor;
        const step = Math.max(24 * scale, Number.isFinite(adjustment.step_increment) ? adjustment.step_increment : 0);
        this._setHorizontal(adjustment.value + delta * step);
        return Clutter.EVENT_STOP;
    }

    _revealButton(button) {
        const scroll = this._scrollView;
        if (!scroll || !this._bar?.visible) return;
        const adjustment = scroll.hadjustment;
        if (!adjustment || adjustment.upper - adjustment.page_size <= adjustment.lower) return;
        const [buttonX] = button.get_transformed_position();
        const [scrollX] = scroll.get_transformed_position();
        const [buttonWidth] = button.get_transformed_size();
        const left = buttonX - scrollX;
        const delta = left < 0 ? left : left + buttonWidth > scroll.width ? left + buttonWidth - scroll.width : 0;
        if (!Number.isFinite(delta) || delta === 0) return;
        const rtl = scroll.get_text_direction() === Clutter.TextDirection.RTL;
        this._setHorizontal(adjustment.value + (rtl ? -delta : delta));
    }

    _positionBar() {
        const monitor = Main.layoutManager.primaryMonitor;
        if (!this._bar || !monitor) return;
        const scale = St.ThemeContext.get_for_stage(global.stage).scale_factor;
        const [, natural] = this._bar.get_preferred_height(monitor.width);
        const height = Math.max(1, Math.min(Math.ceil(natural || 44 * scale), monitor.height));
        const x = monitor.x;
        const y = monitor.y + monitor.height - height;
        if (this._chrome.x !== x || this._chrome.y !== y) this._chrome.set_position(x, y);
        if (this._chrome.width !== monitor.width || this._chrome.height !== height) this._chrome.set_size(monitor.width, height);
        this._reserved = {monitor: monitor.index, x, y, width: monitor.width, height};
    }

    _syncVisibility() {
        if (!this._bar) return;
        const monitor = Main.layoutManager.primaryMonitor;
        const fullscreen = monitor && global.display.get_monitor_in_fullscreen(monitor.index);
        // Keep our content visibility separate: LayoutManager may set its
        // tracked root visible again when overview or popup stacking changes.
        this._bar.visible = !Main.overview.visible && !Main.sessionMode.isLocked && !fullscreen;
    }

    _removeBar() {
        if (this._topbarStyled && Main.panel) Main.panel.remove_style_class_name(TOPBAR_CLASS);
        this._topbarStyled = false;
        if (this._chrome) {
            if (this._chromeAdded) Main.layoutManager.removeChrome(this._chrome);
            this._chrome.destroy();
        } else if (this._bar) this._bar.destroy();
        this._chrome = null;
        this._chromeAdded = false;
        this._bar = null;
        this._appsBox = null;
        this._scrollView = null;
        this._buttons.clear();
        this._order = [];
        this._reserved = null;
    }

    _fail(error) {
        this._blocked = true;
        this._removeSource('_retryId');
        this._removeBar();
        this._state = 'error';
        this._error = error.message;
        try { this._restoreDocks(); }
        catch (restoreError) { this._error += ` ${restoreError.message}`; }
    }
}
