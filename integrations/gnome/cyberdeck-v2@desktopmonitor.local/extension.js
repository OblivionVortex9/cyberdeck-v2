// Fresh integration using Mutter's public trusted-Wayland-client API.
// The interface and data providers remain in the separate C++/QML process.
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import {TaskbarController} from './taskbar.js';

const APP_ID = 'org.desktopmonitor.DesktopMonitorV2';
const BUS_NAME = 'org.desktopmonitor.CyberdeckV2.Gnome';
const OBJECT_PATH = '/org/desktopmonitor/CyberdeckV2/Gnome';
const INTERFACE = `<node><interface name="${BUS_NAME}">
    <method name="Start"><arg type="b" direction="out"/></method>
    <method name="Stop"><arg type="b" direction="out"/></method>
    <method name="GetStatus"><arg type="s" direction="out"/></method>
    <method name="ReloadTaskbar"><arg type="b" direction="out"/></method>
</interface></node>`;

export default class CyberdeckV2Gnome extends Extension {
    enable() {
        if (this._shuttingDown) return;
        if (this._taskbarSuspended) {
            this._taskbarSuspended = false;
            this._taskbar.enable();
            return;
        }
        if (this._enabled) return;
        this._taskbarSuspended = false;
        this._shuttingDown = false;
        this._enabled = true;
        this._taskbar = new TaskbarController(this.path);
        this._taskbar.enable();
        this._wanted = false;
        this._generation = 0;
        this._state = 'stopped';
        this._error = '';
        this._api = '';
        this._client = null;
        this._process = null;
        this._windows = new Map();
        this._signals = [];
        this._placementId = 0;
        this._initialId = 0;
        this._startupId = 0;
        this._stopId = 0;
        this._waitCancel = null;
        this._stopping = false;
        this._lastArea = null;
        this._export = Gio.DBusExportedObject.wrapJSObject(INTERFACE, this);
        this._export.export(Gio.DBus.session, OBJECT_PATH);
        this._busOwner = Gio.bus_own_name_on_connection(Gio.DBus.session, BUS_NAME,
            Gio.BusNameOwnerFlags.NONE, () => {
                if (!this._enabled) return;
                this._initialId = GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
                    this._initialId = 0;
                    if (this._enabled) this.Start();
                    return GLib.SOURCE_REMOVE;
                });
            }, () => {
                this._removeSource('_initialId');
                if (this._enabled) this._fail('The Cyberdeck GNOME bridge D-Bus name could not be acquired.');
            });
        this._connect(global.display, 'window-created', (_display, window) => this._consider(window));
        this._connect(global.window_manager, 'map', (_manager, actor) => {
            this._consider(actor.get_meta_window());
        });
        this._connect(Main.layoutManager, 'monitors-changed', () => this._queuePlacement());
        this._connect(global.display, 'workareas-changed', () => this._queuePlacement());
        this._connect(global.workspace_manager, 'active-workspace-changed', () => this._queuePlacement());
        this._connect(Main.layoutManager.uiGroup, 'destroy', () => this._shutdown());
        this._connect(global, 'shutdown', () => this._shutdown());
    }

    disable() {
        if (this._shuttingDown) return;
        const own = Main.extensionManager.lookup('cyberdeck-v2@desktopmonitor.local');
        if (own?.enabled === true && own.state === 1) {
            this._taskbarSuspended = true;
            if (this._taskbar) this._taskbar.disable(true);
            return; // GNOME's native extension rebase will immediately re-enable.
        }
        this._taskbarSuspended = false;
        if (this._taskbar) this._taskbar.disable();
        this._taskbar = null;
        this._enabled = false;
        this._wanted = false;
        this._stop(true);
        ++this._generation;
        for (const [object, id] of this._signals) object.disconnect(id);
        this._signals = [];
        this._clearWindows();
        for (const key of ['_initialId', '_placementId', '_startupId', '_stopId']) this._removeSource(key);
        if (this._waitCancel) this._waitCancel.cancel();
        this._waitCancel = null;
        if (this._busOwner) Gio.bus_unown_name(this._busOwner);
        this._busOwner = 0;
        if (this._export) this._export.unexport();
        this._export = null;
        this._client = null;
        this._process = null;
    }

    _shutdown() {
        if (this._shuttingDown) return;
        this._shuttingDown = true;
        this._enabled = false;
        this._wanted = false;
        this._taskbarSuspended = false;
        ++this._generation;
        for (const key of ['_initialId', '_placementId', '_startupId', '_stopId']) this._removeSource(key);
        for (const [object, id] of this._signals) object.disconnect(id);
        this._signals = [];
        this._clearWindows();
        if (this._waitCancel) this._waitCancel.cancel();
        this._waitCancel = null;
        // The compositor is shutting down: stop only the owned subprocess,
        // without touching windows or scheduling a later termination callback.
        if (this._process) {
            try { this._process.send_signal(15); }
            catch (_error) { /* An already exited child needs no signal. */ }
        }
        if (this._busOwner) Gio.bus_unown_name(this._busOwner);
        this._busOwner = 0;
        if (this._export) this._export.unexport();
        this._export = null;
        this._client = null;
        this._process = null;
        this._taskbar = null; // Its uiGroup destroy handler already released it.
        this._state = 'stopped';
    }

    _connect(object, signal, callback) {
        this._signals.push([object, object.connect(signal, callback)]);
    }

    _removeSource(key) {
        if (this[key]) GLib.source_remove(this[key]);
        this[key] = 0;
    }

    _capability() {
        if (!Meta.is_wayland_compositor()) throw new Error('This bridge requires a native GNOME Wayland session.');
        const client = Meta.WaylandClient;
        if (!client || typeof client.prototype.owns_window !== 'function')
            throw new Error('Mutter does not provide trusted Wayland window ownership.');
        if (typeof client.new_subprocess === 'function'
            && typeof client.prototype.get_subprocess === 'function'
            && typeof Meta.Window.prototype.set_type === 'function'
            && typeof Meta.Window.prototype.hide_from_window_list === 'function') return '49-50';
        if (typeof client.new === 'function'
            && typeof client.prototype.spawnv === 'function'
            && typeof client.prototype.make_desktop === 'function'
            && typeof client.prototype.hide_from_window_list === 'function') return '46-48';
        throw new Error('Mutter lacks the supported native desktop-role API. No ordinary-window fallback was started.');
    }

    _executable() {
        const file = Gio.File.new_for_path(GLib.build_filenamev([this.path, 'install.json']));
        const info = file.query_info('standard::type,standard::size,standard::is-symlink',
            Gio.FileQueryInfoFlags.NOFOLLOW_SYMLINKS, null);
        if (info.get_file_type() !== Gio.FileType.REGULAR || info.get_is_symlink() || info.get_size() > 16384)
            throw new Error('install.json must be a small regular file written by the per-user installer.');
        const [ok, bytes] = file.load_contents(null);
        if (!ok) throw new Error('Cannot read install.json. Re-run the per-user installer.');
        const config = JSON.parse(new TextDecoder('utf-8', {fatal: true}).decode(bytes));
        if (!config || Array.isArray(config) || Object.keys(config).length !== 1
            || typeof config.executable !== 'string' || !GLib.path_is_absolute(config.executable)
            || /[\u0000-\u001f\u007f]/.test(config.executable))
            throw new Error('install.json must contain only an absolute executable path.');
        const executable = Gio.File.new_for_path(config.executable);
        const executableInfo = executable.query_info('standard::type,standard::is-symlink,access::can-execute',
            Gio.FileQueryInfoFlags.NOFOLLOW_SYMLINKS, null);
        if (executableInfo.get_file_type() !== Gio.FileType.REGULAR || executableInfo.get_is_symlink()
            || !executableInfo.get_attribute_boolean('access::can-execute'))
            throw new Error('The installed C++ renderer is missing or not an executable regular file.');
        return config.executable;
    }

    _area() {
        const primary = Main.layoutManager.primaryMonitor;
        if (!primary || !Number.isInteger(primary.index)) return null;
        const area = Main.layoutManager.getWorkAreaForMonitor(primary.index);
        if (!area || !Number.isFinite(area.x) || !Number.isFinite(area.y)
            || !Number.isFinite(area.width) || !Number.isFinite(area.height)
            || area.width < 1 || area.height < 1) return null;
        return {monitor: primary.index, x: area.x, y: area.y, width: area.width, height: area.height};
    }

    Start() {
        if (!this._enabled) return false;
        this._wanted = true;
        if (this._process) return !this._stopping;
        try {
            this._api = this._capability();
            const executable = this._executable();
            if (!this._area()) {
                this._state = 'waiting-for-display';
                this._error = 'No primary monitor work area is currently available.';
                return false;
            }
            this._error = '';
            this._stopping = false;
            this._state = 'starting';
            const launcher = new Gio.SubprocessLauncher({flags: Gio.SubprocessFlags.NONE});
            launcher.setenv('QT_QPA_PLATFORM', 'wayland', true);
            launcher.setenv('QT_WAYLAND_SHELL_INTEGRATION', 'xdg-shell', true);
            const argv = [executable, '--gnome-shell'];
            if (this._api === '49-50') {
                this._client = Meta.WaylandClient.new_subprocess(global.context, launcher, argv);
                this._process = this._client.get_subprocess();
            } else {
                this._client = Meta.WaylandClient.new(global.context, launcher);
                this._process = this._client.spawnv(global.display, argv);
            }
            if (!this._process) throw new Error('Mutter could not spawn the installed renderer.');
            const process = this._process;
            const generation = ++this._generation;
            this._waitCancel = new Gio.Cancellable();
            process.wait_async(this._waitCancel, (child, result) => {
                let failed = false;
                try { child.wait_finish(result); failed = !child.get_successful(); }
                catch (_error) { failed = true; }
                if (!this._enabled || generation !== this._generation) return;
                const wasStopping = this._stopping;
                this._clearWindows();
                this._removeSource('_startupId');
                this._removeSource('_stopId');
                this._process = null;
                this._client = null;
                this._waitCancel = null;
                this._stopping = false;
                if (this._state !== 'error') {
                    this._state = wasStopping ? 'stopped' : 'error';
                    if (!wasStopping) this._error = failed ? 'The C++ renderer exited unsuccessfully.' : 'The C++ renderer stopped.';
                }
            });
            this._startupId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 5000, () => {
                this._startupId = 0;
                if (!this._windows.size) this._fail('The renderer did not provide an owned native desktop surface within five seconds.');
                return GLib.SOURCE_REMOVE;
            });
            for (const actor of global.get_window_actors()) this._consider(actor.get_meta_window());
            return true;
        } catch (error) {
            this._fail(`Native GNOME desktop integration is unavailable: ${error.message}`);
            return false;
        }
    }

    _consider(window) {
        if (!this._enabled || this._stopping || !this._client || !window) return;
        if (window.get_client_type() !== Meta.WindowClientType.WAYLAND || !this._client.owns_window(window)) return;
        if (window.get_wm_class() !== APP_ID) return;
        if (this._windows.has(window)) return;
        if (this._windows.size) {
            this._fail('The renderer created more than one primary-monitor desktop surface.');
            return;
        }
        try {
            if (window.get_window_type() !== Meta.WindowType.NORMAL)
                throw new Error('The owned surface was not a normal Wayland toplevel before desktop conversion.');
            if (this._api === '49-50') {
                window.set_type(Meta.WindowType.DESKTOP);
                window.hide_from_window_list();
            } else {
                this._client.make_desktop(window);
                this._client.hide_from_window_list(window);
            }
            if (window.get_window_type() !== Meta.WindowType.DESKTOP || !window.is_skip_taskbar())
                throw new Error('Mutter did not confirm native desktop classification.');
            const id = window.connect('unmanaged', () => {
                if (this._windows.has(window)) {
                    window.disconnect(this._windows.get(window));
                    this._windows.delete(window);
                }
            });
            this._windows.set(window, id);
            this._removeSource('_startupId');
            this._state = this._place() ? 'running' : 'waiting-for-display';
        } catch (error) { this._fail(`Could not classify the owned desktop surface: ${error.message}`); }
    }

    _queuePlacement() {
        if (!this._enabled || this._placementId) return;
        this._placementId = GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
            this._placementId = 0;
            if (this._wanted && !this._process && this._state === 'waiting-for-display') this.Start();
            else if (this._process && !this._stopping) {
                try {
                    this._state = this._place() && this._windows.size ? 'running' : 'waiting-for-display';
                } catch (error) { this._fail(`Could not update the desktop work area: ${error.message}`); }
            }
            return GLib.SOURCE_REMOVE;
        });
    }

    _place() {
        if (!this._enabled || this._stopping || !this._client) return false;
        const area = this._area();
        if (!area) { this._lastArea = null; return false; }
        for (const window of this._windows.keys()) {
            if (!this._client.owns_window(window) || window.get_wm_class() !== APP_ID) continue;
            window.move_resize_frame(false, area.x, area.y, area.width, area.height);
        }
        this._lastArea = area;
        return true;
    }

    _clearWindows() {
        for (const [window, id] of this._windows) window.disconnect(id);
        this._windows.clear();
    }

    Stop() {
        this._wanted = false;
        return this._stop(false);
    }

    _stop(immediate) {
        this._removeSource('_startupId');
        this._removeSource('_stopId');
        if (!this._process) return true;
        this._stopping = true;
        if (this._state !== 'error') this._state = 'stopping';
        for (const window of this._windows.keys()) {
            try {
                if (this._client && this._client.owns_window(window) && window.get_wm_class() === APP_ID)
                    window.delete(global.get_current_time());
            } catch (_error) { /* The owned child is still stopped below if its window disappeared. */ }
        }
        const process = this._process;
        const terminate = () => {
            try { process.send_signal(15); }
            catch (_error) { /* An already reaped child needs no further signal. */ }
        };
        if (immediate) terminate();
        else this._stopId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 1500, () => {
            this._stopId = 0;
            if (this._process === process) terminate();
            return GLib.SOURCE_REMOVE;
        });
        return true;
    }

    _fail(message) {
        this._error = message;
        this._state = 'error';
        this._wanted = false;
        this._stop(false);
    }

    ReloadTaskbar() {
        return this._taskbar ? this._taskbar.reload() : false;
    }

    GetStatus() {
        return JSON.stringify({schemaVersion: 1, enabled: this._enabled, state: this._state,
            running: this._state === 'running', api: this._api, error: this._error,
            ownedWindows: this._windows.size, workarea: this._lastArea,
            taskbar: this._taskbar ? this._taskbar.getStatus() : null,
            nativeValidation: 'Requires validation on the target GNOME session.'});
    }
}
