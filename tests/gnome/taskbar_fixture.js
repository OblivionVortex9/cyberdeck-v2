var f={files:{},directories:{'/fixture-config':true},sources:{},nextSource:1,emitters:[],actors:[],monitors:[],chrome:[],
    docks:{},chromeRemovals:0,failChrome:false,disabled:[],restored:[],ledgerBeforeDisable:[],failRestore:false,deferDisable:false,showApps:0,logs:[],fullscreen:false};
var prefPath='/fixture-config/desktop-monitor-v2/gnome-taskbar.json';
var ledgerPath='/fixture-config/desktop-monitor-v2/gnome-taskbar-docks.json';
function Emitter(){this.handlers={};this.next=1;f.emitters.push(this);}
Emitter.prototype.connect=function(name,callback){var id=this.next++;this.handlers[id]=[name,callback];return id;};
Emitter.prototype.disconnect=function(id){delete this.handlers[id];};
Emitter.prototype.emit=function(name){var self=this,args=[this].concat(Array.prototype.slice.call(arguments,1)),result;
    Object.keys(this.handlers).forEach(function(id){var h=self.handlers[id];if(h&&h[0]===name)result=h[1].apply(null,args);});return result;};
function Actor(props){Emitter.call(this);this.children=[];this.parent=null;this.destroyed=false;this.visible=true;
    this.classes=new Set();this.x=0;this.y=0;this.width=0;this.height=0;Object.assign(this,props||{});
    (this.style_class||'').split(' ').filter(Boolean).forEach(x=>this.classes.add(x));f.actors.push(this);
    if(props&&props.child)this.set_child(props.child);}
Actor.prototype=Object.create(Emitter.prototype);
Actor.prototype.add_child=function(child){if(child.parent)child.parent.remove_child(child);this.children.push(child);child.parent=this;};
Actor.prototype.remove_child=function(child){this.children=this.children.filter(x=>x!==child);child.parent=null;};
Actor.prototype.set_child=function(child){this.children.slice().forEach(x=>this.remove_child(x));if(child)this.add_child(child);};
Actor.prototype.get_child=function(){return this.children[0]||null;};
Actor.prototype.set_child_above_sibling=function(child,sibling){this.remove_child(child);var index=this.children.indexOf(sibling);this.children.splice(index+1,0,child);child.parent=this;};
Actor.prototype.set_child_below_sibling=function(child,sibling){this.remove_child(child);var index=sibling?this.children.indexOf(sibling):0;this.children.splice(index,0,child);child.parent=this;};
Actor.prototype.add_style_class_name=function(name){this.classes.add(name);};
Actor.prototype.remove_style_class_name=function(name){this.classes.delete(name);};
Actor.prototype.get_preferred_height=function(){return [44*theme.scale_factor,44*theme.scale_factor];};
Actor.prototype.set_position=function(x,y){this.x=x;this.y=y;};
Actor.prototype.set_size=function(w,h){this.width=w;this.height=h;};
Actor.prototype.get_transformed_position=function(){return [this.testX??this.x,this.testY??this.y];};
Actor.prototype.get_transformed_size=function(){return [this.width,this.height];};
Actor.prototype.get_text_direction=function(){return this.textDirection??0;};
Actor.prototype.destroy=function(){if(this.destroyed)throw new Error('Actor destroyed twice');this.emit('destroy');this.children.slice().forEach(x=>x.destroy());
    if(this.parent)this.parent.remove_child(this);this.destroyed=true;this.handlers={};};
var St={Widget:Actor,BoxLayout:Actor,Button:Actor,Icon:Actor,ScrollView:Actor,PolicyType:{AUTOMATIC:1,NEVER:2},ThemeContext:{get_for_stage:function(){return theme;}}};
var theme=new Emitter();theme.scale_factor=1;
var Meta={WindowType:{NORMAL:0,DIALOG:1,MODAL_DIALOG:2,DESKTOP:3}};
function windowFixture(kind,skip){return {deleted:0,is_skip_taskbar:function(){return !!skip;},get_window_type:function(){return kind;},delete:function(){++this.deleted;}};}
function app(id,windows){return {id:id,windows:windows||[],activations:0,get_id:function(){return this.id;},get_name:function(){return this.id;},
    get_windows:function(){return this.windows;},create_icon_texture:function(size){return new Actor({icon_size:size});},activate:function(){++this.activations;}};}
var appSystem=new Emitter();appSystem.running=[];appSystem.get_running=function(){return this.running;};
var tracker=new Emitter();tracker.focus_app=null;
var favorites=new Emitter();favorites.apps=[];favorites.getFavorites=function(){return this.apps;};
var Shell={AppSystem:{get_default:function(){return appSystem;}},WindowTracker:{get_default:function(){return tracker;}}};
var AppFavorites={getAppFavorites:function(){return favorites;}};
var Main={layoutManager:new Emitter(),overview:new Emitter(),sessionMode:new Emitter(),extensionManager:new Emitter(),panel:new Actor({style_class:'foreign-panel-class'})};
Main.layoutManager.uiGroup=new Actor();Main.layoutManager.uiGroup.add_child(Main.panel);
Main.layoutManager.primaryMonitor={index:0,x:100,y:50,width:1600,height:1000};
Main.layoutManager.addChrome=function(actor,options){if(f.failChrome)throw new Error('Injected chrome registration failure');f.chrome.push({actor:actor,options:options});this.uiGroup.add_child(actor);};
Main.layoutManager.removeChrome=function(actor){if(!f.chrome.some(x=>x.actor===actor))throw new Error('Removed unregistered chrome');++f.chromeRemovals;f.chrome=f.chrome.filter(x=>x.actor!==actor);};
Main.layoutManager.getWorkAreaForMonitor=function(index){var m=this.primaryMonitor;if(!m||index!==m.index)return null;
    var height=m.height-32;f.chrome.forEach(x=>{if(x.options.affectsStruts&&x.actor.visible)height-=x.actor.height;});
    return {x:m.x,y:m.y+32,width:m.width,height:height};};
Main.overview.visible=false;Main.overview.showApps=function(){++f.showApps;};Main.sessionMode.isLocked=false;
Main.extensionManager.lookup=function(uuid){return f.docks[uuid];};
Main.extensionManager.disableExtension=function(uuid){var entry=f.docks[uuid];f.disabled.push(uuid);
    var ledger=f.files[ledgerPath];f.ledgerBeforeDisable.push(!!ledger&&JSON.parse(ledger.text).disabledDocks.includes(uuid));
    if(!entry||entry.refuseDisable)return false;if(!f.deferDisable){entry.enabled=false;entry.state=2;this.emit('extension-state-changed',entry);}return true;};
Main.extensionManager.enableExtension=function(uuid){f.restored.push(uuid);var entry=f.docks[uuid];if(!entry||f.failRestore)return false;
    entry.enabled=true;entry.state=1;this.emit('extension-state-changed',entry);return true;};
var global=new Emitter();Object.assign(global,{display:new Emitter(),stage:{},get_current_time:function(){return 1;}});
global.display.get_monitor_in_fullscreen=function(){return f.fullscreen;};
var Config={PACKAGE_VERSION:'48.4'},Clutter={BinLayout:function(){},EventFlags:{POINTER_EMULATED:1},ScrollDirection:{UP:0,DOWN:1,LEFT:2,RIGHT:3,SMOOTH:4},TextDirection:{LTR:0,RTL:1},EVENT_PROPAGATE:0,EVENT_STOP:1};
var console={error:function(){f.logs.push(Array.prototype.slice.call(arguments).join(' '));}};
function missing(){var error=new Error('Missing fixture file');error.matches=function(domain,code){return domain===91&&code===1;};return error;}
function fileInfo(path){var entry=f.files[path],directory=!!f.directories[path];if(!entry&&!directory)throw missing();
    return {get_file_type:function(){return directory?2:1;},get_is_symlink:function(){return !!entry?.symlink;},
        get_size:function(){return entry?entry.text.length:0;},get_attribute_uint32:function(key){return key==='unix::uid'?(entry?.uid??1000):(entry?.mode??448);}};}
function File(path){this.path=path;}
File.prototype.query_info=function(){return fileInfo(this.path);};
File.prototype.query_exists=function(){return !!f.files[this.path]||!!f.directories[this.path];};
File.prototype.load_contents=function(){var entry=f.files[this.path];if(!entry)throw missing();return [true,entry.text];};
File.prototype.replace_contents=function(bytes,etag,backup,flags){f.files[this.path]={text:String(bytes),mode:flags&1?384:420,uid:1000};return [true];};
File.prototype.delete=function(){delete f.files[this.path];return true;};
File.prototype.monitor_directory=function(){var monitor=new Emitter();monitor.cancelled=false;monitor.cancel=function(){this.cancelled=true;this.handlers={};};f.monitors.push(monitor);return monitor;};
var Gio={File:{new_for_path:function(path){return new File(path);}},FileQueryInfoFlags:{NOFOLLOW_SYMLINKS:1},FileType:{REGULAR:1,DIRECTORY:2},
    FileCreateFlags:{PRIVATE:1,REPLACE_DESTINATION:2},FileMonitorFlags:{WATCH_MOVES:1},IOErrorEnum:{NOT_FOUND:1},io_error_quark:function(){return 91;},
    Credentials:function(){this.get_unix_user=function(){return 1000;};}};
var GLib={PRIORITY_DEFAULT_IDLE:0,PRIORITY_DEFAULT:0,SOURCE_REMOVE:false,SOURCE_CONTINUE:true,
    get_user_config_dir:function(){return '/fixture-config';},build_filenamev:function(parts){return parts.join('/');},
    mkdir_with_parents:function(path){f.directories[path]=true;return 0;},
    idle_add:function(priority,callback){var id=f.nextSource++;f.sources[id]={callback:callback,delay:0};return id;},
    timeout_add:function(priority,delay,callback){var id=f.nextSource++;f.sources[id]={callback:callback,delay:delay};return id;},
    source_remove:function(id){delete f.sources[id];}};
var TextDecoder=function(){this.decode=function(bytes){return String(bytes);};};
var TextEncoder=function(){this.encode=function(text){return text;};};
function putPref(enabled){f.directories['/fixture-config/desktop-monitor-v2']=true;f.files[prefPath]={text:JSON.stringify({schemaVersion:1,enabled:enabled}),mode:384,uid:1000};}
function runIdle(){for(var count=0;count<40;++count){var ids=Object.keys(f.sources).filter(id=>f.sources[id].delay===0);if(!ids.length)return;
    ids.forEach(function(id){var source=f.sources[id];delete f.sources[id];source.callback();});}throw new Error('Unbounded fixture idle loop');}
function runTimer(){var id=Object.keys(f.sources).find(id=>f.sources[id].delay>0);if(id){var source=f.sources[id];delete f.sources[id];source.callback();runIdle();}}
function notifyPreferences(){f.monitors.filter(x=>!x.cancelled).forEach(x=>x.emit('changed',new File(prefPath),null,1));runIdle();}
function signalCount(){return f.emitters.reduce((sum,x)=>sum+Object.keys(x.handlers).length,0);}

function scrollEvent(direction,dx,dy,flags){return {get_flags:function(){return flags||0;},get_scroll_direction:function(){return direction;},get_scroll_delta:function(){return [dx||0,dy||0];}};}
