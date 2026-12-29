package com.issisx.theiadot

import android.app.Activity
import android.content.Context
import android.content.ClipData
import android.content.ClipboardManager
import android.content.res.AssetManager
import android.os.Bundle
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.os.PowerManager
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.MotionEvent
import android.view.ScaleGestureDetector
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import java.io.File
import java.text.DateFormat
import java.util.Date
import java.util.concurrent.atomic.AtomicLong
import java.util.concurrent.atomic.AtomicReference
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import kotlin.math.roundToInt
import kotlin.math.sqrt

internal object Native {
    init { System.loadLibrary("theia") }
    external fun create(assets: AssetManager): Long
    external fun attach(p: Long, surface: Surface)
    external fun detach(p: Long)
    external fun destroy(p: Long)
    external fun reset(p: Long, n: Int, angle: Float, speed: Float, ratio: Float, core: Float, seed: Int, spin: Float)
    external fun recommendedZoom(p: Long): Float
    external fun frame(p: Long, running: Boolean, yaw: Float, pitch: Float, zoom: Float, view: Int, heat: Int): Float
    external fun frameError(p: Long): String?
    external fun diagnosticReport(p: Long): String
    external fun clumpReport(p: Long): String
    external fun clumpMarkers(p: Long): FloatArray
    external fun forecast(p: Long): FloatArray
    external fun contactMph(p: Long): Float
    external fun energyDrift(p: Long): Float
    external fun angularDrift(p: Long): Float
    external fun saveRun(p: Long, path: String, yaw: Float, pitch: Float, zoom: Float, view: Int)
    external fun openRun(p: Long, path: String): IntArray
    external fun replayInfo(p: Long): FloatArray
    external fun replayBookmarks(p: Long): FloatArray
    external fun seekReplay(p: Long, time: Float): Float
    external fun exitReplay(p: Long)
    external fun branchReplay(p: Long): Float
}
data class ImpactSetup(val count: Int=4096, val angle: Float=45f,val speed: Float=1.1f,val ratio:Float=.12f,val core:Float=.31f,val seed:Int=17,val spin:Float=0f)
data class ReplayBookmark(val measuredTime:Float,val frameTime:Float)
data class ReplayStatus(val first:Float=0f,val last:Float=0f,val count:Int=0,val active:Boolean=false,val failed:Boolean=false,val direction:Int=0,val problem:String?=null,val bookmarks:List<ReplayBookmark> = emptyList())
data class ClumpMarker(val x:Float,val y:Float,val id:Int,val kind:Int)
data class FrameStatus(val time:Float=0f,val fps:Float=0f,val ready:Boolean=false,val error:String?=null,val contactMph:Float=0f,val applied:ImpactSetup?=null,val energyDrift:Float=Float.NaN,val angularDrift:Float=Float.NaN,val replay:ReplayStatus=ReplayStatus(),val forecastMinutes:Float=Float.NaN,val forecastMiles:Float=Float.NaN,val clumpReport:String="",val markers:List<ClumpMarker> = emptyList())

private class Simulation(context:Context, private val status:(FrameStatus)->Unit) {
    private val app=context.applicationContext
    private val worker=HandlerThread("Theia-Vulkan").apply{start()}
    private val handler=Handler(worker.looper)
    private val main=Handler(Looper.getMainLooper())
    private var ptr=0L
    private var attached=false
    private var stopped=false
    @Volatile var running=false
    @Volatile var yaw=.08f
    @Volatile var pitch=.17f
    @Volatile var zoom=7.8f
        private set
    private var autoFrame=true
    private val cameraLock=Any()
    private fun applyFraming(){synchronized(cameraLock){if(autoFrame)zoom=Native.recommendedZoom(ptr)}}
    fun zoomBy(factor:Float){if(factor.isFinite()&&factor>0f)synchronized(cameraLock){autoFrame=false;zoom=(zoom/factor).coerceIn(1.8f,35f)}}
    fun fitApproach(){handler.post{if(ptr!=0L&&!stopped&&appliedRevision==requestedPreview.get())synchronized(cameraLock){autoFrame=true;zoom=Native.recommendedZoom(ptr)}}}
    @Volatile var view=16
    @Volatile var clumpLabels=false
    @Volatile var thermal=0
    @Volatile var foreground=true
    @Volatile var setup=ImpactSetup()
    private var lastReport=0L
    private var count=0
    private var lastTime=0f
    private var failure:String?=null
    private var applied:ImpactSetup?=null
    private val requestedPreview=AtomicLong(0)
    private var appliedRevision=-1L
    private val pendingSeek=AtomicReference<Float?>(null)
    @Volatile private var replayDirection=0
    @Volatile var replaySpeed=1f
    private var nativeReplay=false
    private var replayFirst=0f
    private var replayLast=0f
    private var replayWall=0L
    private var replayProblem:String?=null
    private val pm=app.getSystemService(Context.POWER_SERVICE) as PowerManager
    private val listener=PowerManager.OnThermalStatusChangedListener{thermal=it}
    init{
        thermal=pm.currentThermalStatus
        pm.addThermalStatusListener(listener)
        handler.post{try{ptr=Native.create(app.assets)}catch(t:Throwable){reportFailure(t)}}
    }
    private fun reportFailure(t:Throwable){
        failure=t.message ?: t.javaClass.simpleName
        running=false
        main.post{status(FrameStatus(lastTime,0f,false,failure))}
    }
    private val loop=object:Runnable{
        override fun run(){
            if(stopped||!attached||ptr==0L)return
            try{
                if(foreground){
                    val clock=android.os.SystemClock.elapsedRealtime()
                    val requested=pendingSeek.getAndSet(null)
                    if(requested!=null){
                        replayDirection=0
                        try{
                            lastTime=Native.seekReplay(ptr,requested);nativeReplay=true
                            val bounds=Native.replayInfo(ptr);replayFirst=bounds[0];replayLast=bounds[1]
                            replayProblem=null
                        }catch(t:Throwable){replayProblem=t.message ?: "Could not seek replay"}
                        replayWall=clock;lastReport=0
                    }else if(nativeReplay&&replayDirection!=0){
                        // 1x is 0.2 simulation units per wall second (about
                        // 2.7 simulated minutes per second), not GPU frame rate.
                        val dt=((clock-replayWall)/1000f).coerceIn(0f,.1f)
                        val next=(lastTime+replayDirection*replaySpeed*.2f*dt).coerceIn(replayFirst,replayLast)
                        try{if(next!=lastTime)lastTime=Native.seekReplay(ptr,next)
                            if(next<=replayFirst&&replayDirection<0||next>=replayLast&&replayDirection>0)replayDirection=0
                        }catch(t:Throwable){replayDirection=0;replayProblem=t.message ?: "Could not play replay";lastReport=0}
                        replayWall=clock
                    }else replayWall=clock
                    lastTime=Native.frame(ptr,running&&!nativeReplay,yaw,pitch,zoom,view,thermal)
                    val refusal=Native.frameError(ptr)
                    if(refusal!=null)running=false
                    count++
                    val now=android.os.SystemClock.elapsedRealtime()
                    if(now-lastReport>=350){
                        val fps=if(lastReport==0L)0f else count*1000f/(now-lastReport)
                        count=0;lastReport=now
                        val t=lastTime
                        val mph=Native.contactMph(ptr);val actual=applied;val actualRevision=appliedRevision
                        val energy=Native.energyDrift(ptr);val angular=Native.angularDrift(ptr)
                        val bounds=Native.replayInfo(ptr)
                        replayFirst=bounds[0];replayLast=bounds[1];nativeReplay=bounds[4]>0f
                        val rawBookmarks=Native.replayBookmarks(ptr)
                        val bookmarks=(0 until rawBookmarks.size/2).map{ReplayBookmark(rawBookmarks[2*it],rawBookmarks[2*it+1])}
                        val history=ReplayStatus(bounds[0],bounds[1],bounds[3].toInt(),nativeReplay,bounds[5]>0f,replayDirection,replayProblem,bookmarks)
                        val forecast=if(t==0f&&!nativeReplay)Native.forecast(ptr) else floatArrayOf(Float.NaN,Float.NaN)
                        val clumps=Native.clumpReport(ptr)
                        val labels=if(clumpLabels){val raw=Native.clumpMarkers(ptr);(0 until raw.size/4).map { i->ClumpMarker(raw[4*i],raw[4*i+1],raw[4*i+2].toInt(),raw[4*i+3].toInt()) }}else emptyList()
                        main.post{if(requestedPreview.get()==actualRevision)status(FrameStatus(t,fps,true,refusal,mph,actual,energy,angular,history,forecast[0],forecast[1],clumps,labels))}
                    }
                }
                handler.postDelayed(this,if(foreground) 8L else 250L)
            }catch(t:Throwable){reportFailure(t)}
        }
    }
    fun surface(s:Surface){
        handler.post{
            if(stopped||ptr==0L)return@post
            try{
                handler.removeCallbacks(loop)
                // First attach builds compute and applies setup; subsequent attaches preserve GPU particle state.
                Native.attach(ptr,s)
                applyFraming()
                attached=true;failure=null;lastReport=0L
                handler.post(loop)
            }catch(t:Throwable){reportFailure(t)}
        }
    }
    fun detach(){
        val complete=CountDownLatch(1)
        handler.post{
            try{attached=false;handler.removeCallbacks(loop);if(ptr!=0L)Native.detach(ptr)}finally{complete.countDown()}
        }
        complete.await(2,TimeUnit.SECONDS)
    }
    fun preview(p:ImpactSetup, liveAim:Boolean=false){
        setup=p; running=false;replayDirection=0;pendingSeek.set(null)
        val revision=requestedPreview.incrementAndGet()
        handler.removeCallbacksAndMessages(previewToken)
        handler.postAtTime({
            if(ptr!=0L&&!stopped&&requestedPreview.get()==revision)try{Native.reset(ptr,p.count,p.angle,p.speed,p.ratio,p.core,p.seed,p.spin);applyFraming();applied=p;appliedRevision=revision;nativeReplay=false;replayProblem=null;failure=null;lastTime=0f;handler.removeCallbacks(loop);if(attached)handler.post(loop);val mph=Native.contactMph(ptr);val forecast=Native.forecast(ptr);main.post{if(requestedPreview.get()==revision)status(FrameStatus(0f,0f,attached,null,mph,p,forecastMinutes=forecast[0],forecastMiles=forecast[1]))}}catch(t:Throwable){if(requestedPreview.get()==revision)reportFailure(t)}
        },previewToken,android.os.SystemClock.uptimeMillis()+(if(liveAim)0L else 100L))
    }
    private val previewToken=Any()
    fun start(){
        handler.post{
            if(attached&&failure==null&&!nativeReplay){
                // Never start before a pending preview has been applied.
                handler.removeCallbacksAndMessages(previewToken)
                val revision=requestedPreview.get()
                if(appliedRevision!=revision){val p=setup;try{Native.reset(ptr,p.count,p.angle,p.speed,p.ratio,p.core,p.seed,p.spin);applyFraming();applied=p;appliedRevision=revision;lastTime=0f}catch(t:Throwable){reportFailure(t);return@post}}
                running=true
            }
        }
    }
    fun saveRun(file:File, result:(String?)->Unit){
        replayDirection=0
        val y=yaw;val p=pitch;val z=zoom;val v=view
        handler.post{
            if(stopped||ptr==0L||!attached||appliedRevision!=requestedPreview.get()){
                main.post{result("The preview is not ready to save")};return@post
            }
            val error=try{Native.saveRun(ptr,file.absolutePath,y,p,z,v);null}catch(t:Throwable){t.message ?: "Could not save run"}
            main.post{result(error)}
        }
    }
    fun openRun(file:File,result:(ImpactSetup?,String?)->Unit){
        running=false;replayDirection=0;pendingSeek.set(null);handler.removeCallbacksAndMessages(previewToken)
        val revision=requestedPreview.incrementAndGet()
        handler.post{
            if(stopped||ptr==0L||!attached||requestedPreview.get()!=revision){
                main.post{result(null,"Vulkan is not ready")};return@post
            }
            try{
                val b=Native.openRun(ptr,file.absolutePath)
                val p=ImpactSetup(b[0],Float.fromBits(b[1]),Float.fromBits(b[2]),Float.fromBits(b[3]),Float.fromBits(b[4]),b[5],Float.fromBits(b[6]))
                lastTime=Float.fromBits(b[7]);yaw=Float.fromBits(b[8]);pitch=Float.fromBits(b[9]);synchronized(cameraLock){autoFrame=false;zoom=Float.fromBits(b[10])};view=b[11]
                setup=p;applied=p;appliedRevision=revision;nativeReplay=false;replayProblem=null;failure=null;count=0;lastReport=0
                val forecast=if(lastTime==0f)Native.forecast(ptr) else floatArrayOf(Float.NaN,Float.NaN)
                val next=FrameStatus(lastTime,0f,true,null,Float.fromBits(b[12]),p,Float.fromBits(b[13]),Float.fromBits(b[14]),forecastMinutes=forecast[0],forecastMiles=forecast[1])
                main.post{status(next);result(p,null)}
            }catch(t:Throwable){
                // Native validates and allocates before replacing a run.
                // Preserve the old applied setup and let the person resume it.
                if(requestedPreview.get()==revision){applied?.let{setup=it};appliedRevision=revision}
                main.post{result(null,t.message ?: "Could not open run")}
            }
        }
    }
    fun seek(time:Float){running=false;replayDirection=0;pendingSeek.set(time)}
    fun playReplay(direction:Int){replayDirection=direction.coerceIn(-1,1)}
    fun returnLive(result:(String?)->Unit){
        pendingSeek.set(null);replayDirection=0;running=false
        handler.post{
            val error=try{if(ptr==0L||stopped)error("Vulkan is not ready");Native.exitReplay(ptr);nativeReplay=false;replayProblem=null;lastReport=0;null}catch(t:Throwable){t.message ?: "Could not return live"}
            main.post{result(error)}
        }
    }
    fun branchReplay(result:(String?)->Unit){
        pendingSeek.set(null);replayDirection=0;running=false
        handler.post{
            val error=try{if(ptr==0L||stopped)error("Vulkan is not ready");lastTime=Native.branchReplay(ptr);nativeReplay=false;replayProblem=null;lastReport=0;running=true;null}catch(t:Throwable){t.message ?: "Could not branch"}
            main.post{result(error)}
        }
    }
    fun copyReport(result:(String?)->Unit){
        handler.post{
            try{
                if(ptr==0L||stopped)error("Vulkan is not ready")
                val version=app.packageManager.getPackageInfo(app.packageName,0).versionName ?: "Unknown"
                val text="App version: $version\n"+Native.diagnosticReport(ptr)
                main.post{
                    val clipboard=app.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
                    clipboard.setPrimaryClip(ClipData.newPlainText("Theia performance", "Device: ${android.os.Build.MODEL}\n"+text))
                    result(null)
                }
            }catch(t:Throwable){main.post{result(t.message ?: "Could not copy report")}}
        }
    }
    fun pause(){running=false;replayDirection=0}

    fun close(){
        running=false;pm.removeThermalStatusListener(listener)
        handler.post{stopped=true;handler.removeCallbacksAndMessages(null);if(ptr!=0L){Native.destroy(ptr);ptr=0};worker.quitSafely()}
    }
}
private class VulkanView(context:Context, val sim:Simulation):SurfaceView(context), SurfaceHolder.Callback {
    private var lastX=0f;private var lastY=0f
    var aimEnabled=false
    var aimAngle=45f
    var onAim:((Float)->Unit)?=null
    var onAimEnd:(()->Unit)?=null
    private var aimGesture=false
    private var aimStartY=0f
    private var aimStartAngle=0f
    private var lastAimAngle=0f
    private val scale=ScaleGestureDetector(context,object:ScaleGestureDetector.SimpleOnScaleGestureListener(){
        override fun onScale(detector:ScaleGestureDetector):Boolean{
            sim.zoomBy(detector.scaleFactor);return true
        }
    })
    init{holder.addCallback(this);isClickable=true}
    override fun surfaceCreated(holder:SurfaceHolder){sim.surface(holder.surface)}
    override fun surfaceChanged(holder:SurfaceHolder,format:Int,width:Int,height:Int){ /* Vulkan detects swapchain resize. */ }
    override fun surfaceDestroyed(holder:SurfaceHolder){sim.detach()}
    override fun onTouchEvent(event:MotionEvent):Boolean{
        scale.onTouchEvent(event)
        if(event.actionMasked==MotionEvent.ACTION_DOWN){
            lastX=event.x;lastY=event.y;aimGesture=aimEnabled
            if(aimGesture){aimStartY=event.y;aimStartAngle=aimAngle;lastAimAngle=aimAngle}
            return true
        }
        if(event.actionMasked==MotionEvent.ACTION_POINTER_DOWN&&aimGesture){aimGesture=false;onAimEnd?.invoke()}
        if(event.actionMasked==MotionEvent.ACTION_MOVE){
            if(!scale.isInProgress&&event.pointerCount==1){
                if(aimGesture&&aimEnabled){
                    // Upward drag increases the requested angle. This changes
                    // the same actual launch settings as the slider, not a
                    // picture-only offset. A full-height drag spans 85°.
                    val angle=(aimStartAngle+(aimStartY-event.y)*85f/height.coerceAtLeast(1)).coerceIn(0f,85f)
                    if(kotlin.math.abs(angle-lastAimAngle)>=.25f){lastAimAngle=angle;onAim?.invoke(angle)}
                }else if(!aimEnabled){sim.yaw+=(event.x-lastX)*.006f;sim.pitch=(sim.pitch+(event.y-lastY)*.006f).coerceIn(-1.45f,1.45f)}
            }
            lastX=event.x;lastY=event.y
        }
        if((event.actionMasked==MotionEvent.ACTION_UP||event.actionMasked==MotionEvent.ACTION_CANCEL)&&aimGesture){aimGesture=false;onAimEnd?.invoke()}
        return true
    }
}
private val Ink=Color(0xFFE1E7EC)
private val Muted=Color(0xFF91A0AA)
private val Accent=Color(0xFFFFA65C)
private val Field=Color(0xFF151C23)
private val Background=Color(0xFF05070A)

class MainActivity:ComponentActivity(){
    private lateinit var sim:Simulation
    private var frame by mutableStateOf(FrameStatus())
    private var playing by mutableStateOf(false)
    override fun onCreate(savedInstanceState:Bundle?){
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        sim=Simulation(this){frame=it;if(it.error!=null)playing=false}
        val pref=getSharedPreferences("theia_settings",Context.MODE_PRIVATE)
        fun readSetup(prefix:String, defaults:ImpactSetup)=ImpactSetup(pref.getInt(prefix+"count",defaults.count),pref.getFloat(prefix+"angle",defaults.angle),pref.getFloat(prefix+"speed",defaults.speed),pref.getFloat(prefix+"ratio",defaults.ratio),pref.getFloat(prefix+"core",defaults.core),pref.getInt(prefix+"seed",defaults.seed),pref.getFloat(prefix+"spin",defaults.spin))
        val initial=readSetup("",ImpactSetup())
        val initialOwn=readSetup("own_",initial)
        sim.preview(initial)
        setContent{
            MaterialTheme(colorScheme=darkColorScheme(primary=Accent,background=Background,surface=Field,onBackground=Ink,onSurface=Ink)){
                var setup by remember{mutableStateOf(initial)}
                var ownSetup by remember{mutableStateOf(initialOwn)}
                var showControls by remember{mutableStateOf(true)}
                var aimOn by remember{mutableStateOf(false)}
                var showClumps by remember{mutableStateOf(false)}
                var labelsOn by remember{mutableStateOf(false)}
                var view by remember{mutableIntStateOf(16)}
                var dirty by remember{mutableStateOf(false)}
                val runDirectory=remember{File(filesDir,"runs")}
                val installedVersion=remember{packageManager.getPackageInfo(packageName,0).versionName ?: "Unknown version"}
                fun savedFiles()=runDirectory.listFiles{f->f.isFile&&f.extension=="theia"}?.sortedByDescending{it.lastModified()}.orEmpty()
                var saved by remember{mutableStateOf(savedFiles())}
                var savedDialog by remember{mutableStateOf(false)}
                var runBusy by remember{mutableStateOf(false)}
                var runMessage by remember{mutableStateOf<String?>(null)}
                var deleteFile by remember{mutableStateOf<File?>(null)}
                var playbackSpeed by remember{mutableFloatStateOf(1f)}
                var scrubPreview by remember{mutableStateOf<Float?>(null)}
                if(savedDialog)AlertDialog(onDismissRequest={if(!runBusy)savedDialog=false},title={Text("Saved runs")},
                    text={Column(Modifier.verticalScroll(rememberScrollState())){
                        runMessage?.let{Text(it,fontSize=12.sp,color=Muted)}
                        if(saved.isEmpty())Text("No saved runs yet.")
                        else saved.forEach{file->
                            Text(DateFormat.getDateTimeInstance().format(Date(file.lastModified())),fontWeight=FontWeight.Medium)
                            Text("%.1f MB".format(file.length()/1_000_000.0),fontSize=12.sp,color=Muted)
                            Row(verticalAlignment=Alignment.CenterVertically){
                                TextButton(enabled=!runBusy&&frame.ready,onClick={
                                    runBusy=true;playing=false;sim.openRun(file){loaded,error->
                                        runBusy=false
                                        if(loaded!=null){aimOn=false;setup=loaded;view=sim.view;dirty=true;savedDialog=false;runMessage="Saved run opened"}
                                        else runMessage=error
                                    }
                                }){Text("Open")}
                                TextButton(enabled=!runBusy,onClick={deleteFile=file}){Text("Delete",color=Muted)}
                            }
                            HorizontalDivider(color=Field)
                        }
                    }},
                    confirmButton={TextButton(enabled=!runBusy,onClick={savedDialog=false}){Text("Close")}})
                deleteFile?.let{file->AlertDialog(onDismissRequest={deleteFile=null},title={Text("Delete saved run?")},
                    text={Text("This permanently removes this saved run, not the simulation currently on screen.")},
                    confirmButton={TextButton(onClick={runMessage=if(file.delete())"Saved run deleted" else "Could not delete saved run";saved=savedFiles();deleteFile=null}){Text("Delete")}},
                    dismissButton={TextButton(onClick={deleteFile=null}){Text("Keep")}})}

                fun persistSetup(p:ImpactSetup){
                    val edit=pref.edit()
                    fun put(prefix:String,value:ImpactSetup){
                        edit.putInt(prefix+"count",value.count).putFloat(prefix+"angle",value.angle).putFloat(prefix+"speed",value.speed)
                            .putFloat(prefix+"ratio",value.ratio).putFloat(prefix+"core",value.core).putInt(prefix+"seed",value.seed).putFloat(prefix+"spin",value.spin)
                    }
                    put("",p);put("own_",ownSetup);edit.apply()
                }
                fun change(p:ImpactSetup, liveAim:Boolean=false, custom:Boolean=true){
                    if(custom)ownSetup=p
                    setup=p;dirty=false;sim.preview(p,liveAim);playing=false;frame=frame.copy(ready=false)
                    if(!liveAim)persistSetup(p)
                }
                val aimingAvailable=!playing&&frame.time==0f&&!dirty&&!runBusy&&!frame.replay.active
                fun toggleRun(){
                    if(frame.replay.active){sim.returnLive{error->runMessage=error;playing=false}}
                    else if(playing){sim.pause();playing=false}
                    else{aimOn=false;sim.start();playing=true;dirty=true;showControls=false}
                }
                val picture:@Composable (Modifier)->Unit={mod->
                    Box(mod.background(Background)){
                        AndroidView(factory={VulkanView(it,sim)},modifier=Modifier.fillMaxSize(),update={v->
                            v.aimEnabled=aimOn&&aimingAvailable;v.aimAngle=setup.angle
                            v.onAim={angle->if(aimOn&&aimingAvailable)change(setup.copy(angle=angle),liveAim=true)}
                            v.onAimEnd={persistSetup(setup)}
                        })
                        if(labelsOn&&frame.ready&&frame.applied==setup)BoxWithConstraints(Modifier.fillMaxSize()){
                            val drawn=mutableListOf<ClumpMarker>()
                            for(marker in frame.markers){
                                if(drawn.none{ kotlin.math.abs(it.x-marker.x)<.18f&&kotlin.math.abs(it.y-marker.y)<.07f }){
                                    drawn.add(marker)
                                    val x=(maxWidth.value*marker.x-32f).coerceIn(4f,(maxWidth.value-110f).coerceAtLeast(4f)).dp
                                    val y=(maxHeight.value*marker.y+9f).coerceIn(4f,(maxHeight.value-30f).coerceAtLeast(4f)).dp
                                    Text(when(marker.kind){0->"EARTH";1->"THEIA";2->"MOON SEED?";4->"LARGEST";else->"CLUMP ${marker.id}"},
                                        Modifier.offset(x=x,y=y).background(Color(0xC005070A)).padding(horizontal=4.dp,vertical=2.dp),color=Ink,fontSize=10.sp,fontWeight=FontWeight.Medium)
                                }
                            }
                        }
                        Column(Modifier.align(Alignment.TopStart).padding(18.dp)){
                            Text("THEIA",fontSize=13.sp,fontWeight=FontWeight.Bold,letterSpacing=5.sp,color=Muted)
                            Text(if(frame.error!=null)if(frame.ready)"SIMULATION PAUSED" else "GPU unavailable" else if(frame.replay.active)"REPLAY" else if(playing)"LIVE IMPACT" else if(frame.time>0)"PAUSED" else "APPROACH",fontSize=25.sp,fontWeight=FontWeight.SemiBold,color=Ink)
                            Text(if(frame.error!=null)frame.error.orEmpty() else if(frame.ready)"%.1f min    ·    %d frames/s".format(frame.time*805/60,frame.fps.roundToInt()) else "Starting Vulkan…",fontSize=12.sp,color=Muted)
                            if(frame.ready&&!playing&&frame.time==0f&&!frame.replay.active&&frame.forecastMinutes.isFinite()){
                                Text("Forecast: %.1f min to contact".format(frame.forecastMinutes),fontSize=11.sp,color=Color(0xFF70C3D7))
                                Text("Impact offset: %,.0f mi".format(frame.forecastMiles),fontSize=11.sp,color=Color(0xFFE8AE62))
                            }
                        }
                        Text(if(aimOn&&aimingAvailable)"Drag up/down to aim  ·  Pinch to zoom" else "Drag to orbit  ·  Pinch to zoom",Modifier.align(Alignment.BottomStart).padding(start=14.dp,bottom=14.dp,end=if(showControls)14.dp else 112.dp),fontSize=11.sp,color=Muted)
                        Column(Modifier.align(Alignment.TopEnd).padding(8.dp),horizontalAlignment=Alignment.End){
                            TextButton(onClick={showControls=!showControls}){Text(if(showControls)"Hide controls" else "Controls",color=Ink)}
                            if(aimingAvailable)TextButton(onClick={
                                aimOn=!aimOn
                                if(aimOn){sim.yaw=0f;sim.pitch=0f}
                            }){Text(if(aimOn)"Orbit mode" else "Aim mode",color=if(aimOn)Accent else Ink)}
                        }
                        if(!showControls)FilledTonalButton(enabled=frame.ready&&!runBusy,onClick={toggleRun()},modifier=Modifier.align(Alignment.BottomEnd).padding(12.dp)){
                            Text(if(frame.replay.active)"Live" else if(playing)"Pause" else if(frame.time>0)"Resume" else "Start")
                        }
                    }
                }
                val controls:@Composable (Modifier)->Unit={mod->
                    Column(mod.background(Background).padding(horizontal=18.dp).verticalScroll(rememberScrollState()),verticalArrangement=Arrangement.spacedBy(9.dp)){
                        Row(Modifier.fillMaxWidth(),verticalAlignment=Alignment.CenterVertically,horizontalArrangement=Arrangement.SpaceBetween){
                            Text("IMPACT INSTRUMENT",fontSize=11.sp,letterSpacing=2.sp,color=Muted)
                            Text("$installedVersion · ANEOS tree solver",fontSize=10.sp,color=Muted)
                        }
                        Button(enabled=frame.ready&&!runBusy,onClick={toggleRun()},modifier=Modifier.fillMaxWidth().height(50.dp),colors=ButtonDefaults.buttonColors(containerColor=Accent,contentColor=Background)){
                            Text(if(frame.replay.active)"RETURN TO LIVE" else if(playing)"PAUSE" else if(frame.time>0)"RESUME" else "START",fontSize=18.sp,fontWeight=FontWeight.Bold)
                        }
                        if((frame.time>0||dirty)&&!frame.replay.active)OutlinedButton(enabled=!runBusy,onClick={aimOn=false;change(setup)},modifier=Modifier.fillMaxWidth()){Text("New crash")}
                        if(frame.time>0f&&!frame.replay.active){
                            val e=if(frame.energyDrift.isFinite())"%+.4f%%".format(frame.energyDrift) else "—"
                            val a=if(frame.angularDrift.isFinite())"%.4f%%".format(frame.angularDrift) else "—"
                            Text("Energy drift (incl. radiation) $e · Angular drift $a",fontSize=12.sp,color=Ink)
                            Text("Tree estimate · — means the reference is near zero or unavailable",fontSize=10.sp,color=Muted)
                        }
                        if(frame.ready&&frame.applied==setup&&frame.clumpReport.isNotEmpty()&&!('\n' in frame.clumpReport))Text(frame.clumpReport,fontSize=11.sp,color=Muted)
                        if(frame.ready&&frame.applied==setup&&'\n' in frame.clumpReport){
                            TextButton(onClick={showClumps=!showClumps}){Text((if(showClumps)"Hide clumps" else "Clumps and orbits")+" · "+frame.clumpReport.substringBefore('\n'),fontSize=12.sp)}
                            if(showClumps)Text(frame.clumpReport.substringAfter('\n',frame.clumpReport),fontSize=12.sp,color=Ink)
                            FilterChip(selected=labelsOn,onClick={labelsOn=!labelsOn;sim.clumpLabels=labelsOn},label={Text("Clump labels",fontSize=11.sp)})
                        }
                        if(frame.replay.active){
                            Text("Replay · ${frame.replay.count} frames · "+when{frame.replay.direction>0->"Playing";frame.replay.direction<0->"Reverse";else->"Paused"},color=Ink,fontSize=14.sp,fontWeight=FontWeight.Medium)
                            if(frame.replay.last>frame.replay.first){
                                Slider(value=(scrubPreview ?: frame.time).coerceIn(frame.replay.first,frame.replay.last),
                                    onValueChange={scrubPreview=it;sim.seek(it)},onValueChangeFinished={scrubPreview=null},
                                    valueRange=frame.replay.first..frame.replay.last)
                                Row(Modifier.fillMaxWidth(),horizontalArrangement=Arrangement.spacedBy(4.dp)){
                                    OutlinedButton(onClick={sim.playReplay(-1)},modifier=Modifier.weight(1f)){Text("Reverse")}
                                    OutlinedButton(onClick={sim.playReplay(0)},modifier=Modifier.weight(1f)){Text("Pause")}
                                    OutlinedButton(onClick={sim.playReplay(1)},modifier=Modifier.weight(1f)){Text("Play")}
                                }
                                Setting("Playback speed","%.1f×".format(playbackSpeed),playbackSpeed,.1f..4f){playbackSpeed=it;sim.replaySpeed=it}
                                Text("1× shows 2.7 simulated minutes per second. Between recorded frames, motion is interpolated; encounters may leave larger gaps.",fontSize=10.sp,color=Muted)
                                if(frame.replay.bookmarks.isNotEmpty()){
                                    Text("Recorded close encounters",fontSize=12.sp,color=Ink,fontWeight=FontWeight.Medium)
                                    frame.replay.bookmarks.takeLast(8).forEach{mark->
                                        TextButton(onClick={scrubPreview=null;sim.seek(mark.frameTime)},modifier=Modifier.fillMaxWidth()){
                                            Text("Encounter %.2f min · view %.2f min".format(mark.measuredTime*805/60,mark.frameTime*805/60),fontSize=12.sp,color=Ink)
                                        }
                                    }
                                    Text("Particles from opposite bodies came within one smoothing length. This is a measured close encounter, not exact solid contact.",fontSize=10.sp,color=Muted)
                                }
                            }
                            OutlinedButton(enabled=!runBusy,onClick={
                                runBusy=true;sim.branchReplay{error->runBusy=false;runMessage=error;playing=error==null;dirty=true}
                            },modifier=Modifier.fillMaxWidth()){Text("Branch from nearest recorded frame")}
                            Text("Branching replaces later buffered frames. Return to live to keep them.",fontSize=10.sp,color=Muted)
                        }else if(frame.replay.count>1){
                            OutlinedButton(enabled=frame.ready&&!runBusy,onClick={playing=false;sim.seek(frame.replay.first)},modifier=Modifier.fillMaxWidth()){Text("Replay (${frame.replay.count} frames)"+if(frame.replay.bookmarks.isNotEmpty())" · ${frame.replay.bookmarks.size} encounters" else "")}
                        }
                        frame.replay.problem?.let{Text(it,fontSize=11.sp,color=Muted)}
                        if(frame.replay.failed)Text("Replay recording stopped: compression or memory limit.",fontSize=11.sp,color=Muted)
                        OutlinedButton(enabled=frame.ready&&!runBusy&&frame.applied==setup,onClick={
                            if(!runDirectory.exists()&&!runDirectory.mkdirs()){runMessage="Could not create saved-run folder"}
                            else {runBusy=true
                                val file=File(runDirectory,"run-"+System.currentTimeMillis()+".theia")
                                sim.saveRun(file){error->runBusy=false;runMessage=error ?: "Run saved";saved=savedFiles()}
                            }
                        },modifier=Modifier.fillMaxWidth()){Text(if(runBusy)"Working…" else if(frame.replay.active)"Save nearest recorded frame" else "Save this run")}
                        TextButton(enabled=!runBusy,onClick={saved=savedFiles();savedDialog=true}){Text("Saved runs (${saved.size})")}
                        TextButton(enabled=frame.ready&&!runBusy,onClick={sim.copyReport{error->runMessage=error ?: "Performance report copied. Paste it to your reviewer."}}){Text("Copy performance report")}
                        runMessage?.let{Text(it,fontSize=11.sp,color=Muted)}
                        Text("View",color=Muted,fontSize=11.sp)
                        Row(Modifier.fillMaxWidth(),horizontalArrangement=Arrangement.spacedBy(5.dp)){
                            listOf("Surface","Material","Speed","Heat band").forEachIndexed{i,name->
                                FilterChip(selected=(view and 7)==i,onClick={view=(view and 24) or i;sim.view=view},label={Text(name,fontSize=11.sp)},modifier=Modifier.weight(1f))
                            }
                        }
                        Row(horizontalArrangement=Arrangement.spacedBy(7.dp)){
                            FilterChip(selected=(view and 7)==4,onClick={view=(view and 24) or 4;sim.view=view},label={Text("Bare particles",fontSize=11.sp)})
                            FilterChip(selected=(view and 7)==5,onClick={view=(view and 24) or 5;sim.view=view},label={Text("Matter phase",fontSize=11.sp)})
                        }
                        Row(horizontalArrangement=Arrangement.spacedBy(7.dp)){
                            FilterChip(selected=(view and 8)!=0,onClick={view=view xor 8;sim.view=view},label={Text("Cut open",fontSize=11.sp)})
                            FilterChip(selected=(view and 16)!=0,onClick={view=view xor 16;sim.view=view},label={Text("Shock fronts",fontSize=11.sp)})
                        }
                        if((view and 7)==5)Text("Blue: solid · gold: melting · orange: liquid · violet: mixed vapor · cyan: gas · cream: supercritical · gray: unknown. Equilibrium estimate.",fontSize=11.sp,color=Muted)
                        if(!playing&&frame.time==0f&&!dirty&&!runBusy&&!frame.replay.active){
                            Row(Modifier.fillMaxWidth(),verticalAlignment=Alignment.CenterVertically,horizontalArrangement=Arrangement.SpaceBetween){
                                Text("Approach presets",fontSize=14.sp,fontWeight=FontWeight.Medium,color=Ink)
                                TextButton(enabled=frame.ready,onClick={sim.fitApproach()}){Text("Fit scene",fontSize=12.sp,color=Ink)}
                            }
                            listOf("Moon-forming candidate" to ImpactSetup(setup.count,45f,1.08f,.12f,.31f,setup.seed,0f),
                                   "Glancing impact" to ImpactSetup(setup.count,70f,1.3f,.15f,.31f,setup.seed,0f),
                                   "Head-on" to ImpactSetup(setup.count,0f,1.1f,.12f,.31f,setup.seed,0f)).forEach{(name,parameters)->
                                OutlinedButton(onClick={change(parameters,custom=false)},modifier=Modifier.fillMaxWidth()){Text(name)}
                            }
                            OutlinedButton(onClick={change(ownSetup,custom=false)},modifier=Modifier.fillMaxWidth()){Text("My own")}
                            Text("Presets describe input, not verified moon outcomes.",fontSize=11.sp,color=Muted)
                            Setting("Impact angle","%.0f°".format(setup.angle),setup.angle,0f..85f){change(setup.copy(angle=it))}
                            val mph=if(frame.applied==setup&&frame.contactMph>0f)"%,.0f mph".format(frame.contactMph) else "Calculating…"
                            Setting("Contact speed",mph,setup.speed,.75f..2f){change(setup.copy(speed=it))}
                            Setting("Mass ratio","%.2f".format(setup.ratio),setup.ratio,.03f..1f){change(setup.copy(ratio=it))}
                            Setting("Iron core","%.0f%%".format(setup.core*100),setup.core,.10f..0.65f){change(setup.copy(core=it))}
                            Setting("Spin","%.2f".format(setup.spin),setup.spin,-0.6f..0.6f){change(setup.copy(spin=it))}
                            Text("Particle count",fontSize=12.sp,color=Muted)
                            Row(Modifier.fillMaxWidth(),horizontalArrangement=Arrangement.spacedBy(7.dp)){
                                listOf(2048,4096,8192).forEach{n->FilterChip(selected=setup.count==n,onClick={change(setup.copy(count=n))},label={Text("%,d".format(n))},modifier=Modifier.weight(1f))}
                            }
                            Row(Modifier.fillMaxWidth(),horizontalArrangement=Arrangement.spacedBy(7.dp)){
                                listOf(32000,100000,250000).forEach{n->FilterChip(selected=setup.count==n,onClick={change(setup.copy(count=n))},label={Text("%,d".format(n))},modifier=Modifier.weight(1f))}
                            }
                            Text("Tree gravity · adaptive step · phone speed not proven.",fontSize=11.sp,color=Muted)
                            OutlinedButton(onClick={change(setup.copy(seed=setup.seed+1))},modifier=Modifier.fillMaxWidth()){Text("New seed ${setup.seed}")}
                        }else{
                            Text("GPU ANEOS tree solver · ${setup.count} particles",color=Muted,fontSize=12.sp)
                        }
                        Text("ANEOS material data: Dou 2024 (CC BY 4.0). Saved runs and replay branches retain exact particles. Phase view uses original ANEOS coexistence curves. Cooling estimates emission from an opaque outer surface, not vapor opacity. Fold performance is not proven.",fontSize=11.sp,color=Muted)
                        Spacer(Modifier.height(14.dp))
                    }
                }
                BoxWithConstraints(Modifier.fillMaxSize().background(Background).safeDrawingPadding()){
                    if(maxWidth>maxHeight&&showControls)Row(Modifier.fillMaxSize()){picture(Modifier.weight(1f).fillMaxHeight());controls(Modifier.width(306.dp).fillMaxHeight())}
                    else Column(Modifier.fillMaxSize()){picture(Modifier.fillMaxWidth().weight(if(showControls)1.2f else 1f));if(showControls)controls(Modifier.fillMaxWidth().weight(1f))}
                }
            }
        }
    }
    override fun onPause(){super.onPause();sim.foreground=false;sim.pause();playing=false}
    override fun onResume(){super.onResume();if(::sim.isInitialized)sim.foreground=true}
    override fun onDestroy(){sim.close();super.onDestroy()}
}
@Composable private fun Setting(label:String,value:String,current:Float,range:ClosedFloatingPointRange<Float>,change:(Float)->Unit){
    Column{
        Row(Modifier.fillMaxWidth(),horizontalArrangement=Arrangement.SpaceBetween){Text(label,fontSize=13.sp,color=Ink);Text(value,fontSize=13.sp,color=Accent)}
        Slider(value=current,onValueChange=change,valueRange=range)
    }
}
