package com.frictionalgames.nakedpenumbra;

import android.content.Context;
import android.content.res.AssetManager;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

public final class PenumbraBridge {
    private static final String TAG = "NakedPenumbra";
    private static boolean sLibraryLoaded = false;

    private PenumbraBridge() {}

    public static synchronized void ensureLibraryLoaded() {
        if (!sLibraryLoaded) {
            System.loadLibrary("main");
            sLibraryLoaded = true;
        }
    }

    public static native void nativeSetPaths(String gameDataDir, String coreDir, String userDataDir);
    public static native boolean nativeHasValidGameData(String gameDataDir);

    public static File getGameDataDir(Context context) {
        return new File(context.getFilesDir(), "gamedata");
    }

    public static File getCoreDir(Context context) {
        return new File(context.getFilesDir(), "core");
    }

    public static File getUserDataDir(Context context) {
        return new File(context.getFilesDir(), "userdata");
    }

    public static boolean hasValidGameData(Context context) {
        File dir = getGameDataDir(context);
        if (!dir.isDirectory()) return false;
        File resources = new File(dir, "resources.cfg");
        File configDir = new File(dir, "config");
        return resources.isFile() && configDir.isDirectory();
    }

    public static void extractBundledCoreAssets(Context context) throws IOException {
        File coreDir = getCoreDir(context);
        AssetManager assets = context.getAssets();
        copyAssetTree(assets, "core", coreDir);
        Log.i(TAG, "Core shaders/textures staged at " + coreDir.getAbsolutePath());
    }

    private static void copyAssetTree(AssetManager assets, String assetPath, File destDir) throws IOException {
        String[] children = assets.list(assetPath);
        if (children == null || children.length == 0) {
            File parent = destDir.getParentFile();
            if (parent != null && !parent.exists()) {
                parent.mkdirs();
            }
            try (InputStream in = assets.open(assetPath);
                 OutputStream out = new FileOutputStream(destDir)) {
                byte[] buf = new byte[16384];
                int read;
                while ((read = in.read(buf)) != -1) {
                    out.write(buf, 0, read);
                }
            }
            return;
        }

        if (!destDir.exists()) {
            destDir.mkdirs();
        }
        for (String child : children) {
            copyAssetTree(assets, assetPath + "/" + child, new File(destDir, child));
        }
    }
}
