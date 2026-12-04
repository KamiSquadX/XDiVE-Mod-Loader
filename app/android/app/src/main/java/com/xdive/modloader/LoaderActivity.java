package com.xdive.modloader;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.Settings;
import org.libsdl.app.SDLActivity;
// The whole launcher is native (libmain.so): SDL3 + Dear ImGui. These helpers are called from it through JNI.
public class LoaderActivity extends SDLActivity {
    @Override protected String[] getLibraries() { return new String[] { "SDL3", "main" }; }
    public boolean hasAllFiles() {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        return checkSelfPermission(android.Manifest.permission.WRITE_EXTERNAL_STORAGE) == android.content.pm.PackageManager.PERMISSION_GRANTED;
    }
    public void askAllFiles() {
        runOnUiThread(() -> {
            try {
                if (Build.VERSION.SDK_INT >= 30) {
                    Intent i = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + getPackageName()));
                    try { startActivity(i); } catch (Exception e) { startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION)); }
                } else requestPermissions(new String[] { android.Manifest.permission.READ_EXTERNAL_STORAGE, android.Manifest.permission.WRITE_EXTERNAL_STORAGE }, 1);
            } catch (Exception e) { }
        });
    }
    public int maxRefreshRate() {   // highest refresh rate the screen supports, in Hz
        try { float best = 0; android.view.Display d = getWindowManager().getDefaultDisplay();
            if (Build.VERSION.SDK_INT >= 23) for (android.view.Display.Mode m : d.getSupportedModes()) best = Math.max(best, m.getRefreshRate());
            best = Math.max(best, d.getRefreshRate()); return Math.round(best); } catch (Exception e) { return 0; }
    }
    public void openSettings() { runOnUiThread(() -> { try { Intent i = new Intent(Settings.ACTION_SETTINGS); i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK); startActivity(i); } catch (Exception e) { } }); }
}
