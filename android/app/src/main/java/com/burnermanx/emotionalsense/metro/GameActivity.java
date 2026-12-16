package com.burnermanx.emotionalsense.metro;

import android.content.Intent;
import android.os.Bundle;
import android.view.ViewGroup;
import android.view.WindowManager;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.util.ArrayList;

/**
 * Minimal Android test harness for EmotionalSense-Metro. The player data (disc, module, ms,
 * launcher.json, scripts) lives in the app's external files directory and is pushed with adb;
 * --data/--ms point the existing host at it. A full launcher/SAF/on-device build front end is
 * future work.
 */
public class GameActivity extends SDLActivity {

    static native void nativeSetTouchState(int buttons, int lx, int ly, int triggers);

    private String dataDir() {
        Intent it = getIntent();
        String d = it != null ? it.getStringExtra("data") : null;
        if (d != null && !d.isEmpty()) return d;
        File ext = getExternalFilesDir(null);
        return (ext != null ? ext : getFilesDir()).getAbsolutePath();
    }

    private String edition() {
        Intent it = getIntent();
        String e = it != null ? it.getStringExtra("edition") : null;
        return "bs".equals(e) ? "bs" : "ce";
    }

    private String gameLib() {
        return "emotionalsense_metro_game_" + edition();
    }

    @Override
    protected String[] getLibraries() {
        return new String[]{"SDL2", "avutil", "avcodec"};
    }

    @Override
    public void loadLibraries() {
        super.loadLibraries();
        System.load(getApplicationInfo().nativeLibraryDir + "/lib" + gameLib() + ".so");
    }

    @Override
    protected String getMainSharedObject() {
        return getApplicationInfo().nativeLibraryDir + "/lib" + gameLib() + ".so";
    }

    private static void setEnv(String key, String value) {
        if (key != null && !key.isEmpty() && value != null) nativeSetenv(key, value);
    }

    private void applyEnvironment() {
        Intent it = getIntent();
        if (it == null) return;
        setEnv("EMOTIONALSENSE_METRO_DATA", dataDir());
        if (it.getBooleanExtra("perf", false)) setEnv("EMOTIONALSENSE_METRO_PERF", "1");
        String script = it.getStringExtra("script");
        if (script != null && !script.isEmpty()) setEnv("EMOTIONALSENSE_METRO_SCRIPT", script);
        if (it.getBooleanExtra("autoplay", false)) setEnv("EMOTIONALSENSE_METRO_AUTOPLAY", "1");
        String linkCharts = it.getStringExtra("link_charts");
        if (linkCharts != null && !linkCharts.isEmpty()) setEnv("EMOTIONALSENSE_METRO_LINK_CHARTS", linkCharts);
        String clock = it.getStringExtra("clock");
        if (clock != null && !clock.isEmpty()) setEnv("EMOTIONALSENSE_METRO_CLOCK", clock);
        String log = it.getStringExtra("log");
        if (log != null && !log.isEmpty()) setEnv("EMOTIONALSENSE_METRO_LOG", log);
        String audioDriver = it.getStringExtra("audio_driver");
        if (audioDriver != null && !audioDriver.isEmpty()) setEnv("SDL_AUDIODRIVER", audioDriver);
        String env = it.getStringExtra("env");
        if (env != null && !env.isEmpty()) {
            for (String kv : env.split(";")) {
                int i = kv.indexOf('=');
                if (i > 0) setEnv(kv.substring(0, i).trim(), kv.substring(i + 1).trim());
            }
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        applyEnvironment();
        Intent it = getIntent();
        boolean touch = it == null || it.getBooleanExtra("touch", it.getStringExtra("script") == null || it.getStringExtra("script").isEmpty());
        if (touch && mLayout != null) {
            mLayout.addView(new TouchOverlay(this),
                    new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        }
        if (it == null || it.getBooleanExtra("keep_screen", true)) {
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        }
    }

    @Override
    protected String[] getArguments() {
        Intent it = getIntent();
        ArrayList<String> args = new ArrayList<>();
        args.add("--data");
        args.add(dataDir());
        String renderer = it != null ? it.getStringExtra("renderer") : null;
        args.add("--renderer");
        args.add(renderer != null && !renderer.isEmpty() ? renderer : "vulkan");
        String internal = it != null ? it.getStringExtra("internal_scale") : null;
        args.add("--internal-scale");
        args.add(internal != null && !internal.isEmpty() ? internal : "1");
        String frames = it != null ? it.getStringExtra("frames") : null;
        if (frames != null && !frames.isEmpty()) {
            args.add("--frames");
            args.add(frames);
        }
        String config = it != null ? it.getStringExtra("config") : null;
        if (config != null && !config.isEmpty()) {
            args.add("--config");
            args.add(config);
        }
        return args.toArray(new String[0]);
    }
}
