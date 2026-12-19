package com.frictionalgames.nakedpenumbra;

import android.app.Activity;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.provider.DocumentsContract;
import android.util.Log;
import android.view.View;
import android.widget.Button;
import android.widget.ProgressBar;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicInteger;

public class DataPrepActivity extends Activity {
    public static final String EXTRA_FORCE_DATA_PREP = "force_data_prep";
    private static final int REQ_OPEN_DOCUMENT_TREE = 1001;
    private static final String TAG = "NakedPenumbraDataPrep";

    private TextView statusText;
    private TextView detailText;
    private ProgressBar progressBar;
    private Button selectFolderButton;
    private Button launchButton;

    private final ExecutorService executor = Executors.newSingleThreadExecutor();
    private volatile boolean isCopying = false;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        boolean forcePrep = getIntent().getBooleanExtra(EXTRA_FORCE_DATA_PREP, false);
        if (!forcePrep && PenumbraBridge.hasValidGameData(this)) {
            launchGameAndFinish();
            return;
        }

        setContentView(R.layout.activity_data_prep);

        statusText = findViewById(R.id.status_text);
        detailText = findViewById(R.id.detail_text);
        progressBar = findViewById(R.id.progress_bar);
        selectFolderButton = findViewById(R.id.btn_select_folder);
        launchButton = findViewById(R.id.btn_launch_game);

        selectFolderButton.setOnClickListener(v -> openFolderPicker());
        launchButton.setOnClickListener(v -> launchGameAndFinish());

        refreshUiState();
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        executor.shutdownNow();
    }

    private void refreshUiState() {
        boolean ready = PenumbraBridge.hasValidGameData(this);
        launchButton.setEnabled(ready && !isCopying);
        selectFolderButton.setEnabled(!isCopying);
        progressBar.setVisibility(isCopying ? View.VISIBLE : View.INVISIBLE);

        if (isCopying) {
            return;
        }
        if (ready) {
            statusText.setText("Game data is ready in local storage.");
            detailText.setText("Connect a gamepad, mouse, or keyboard and tap Launch.\nYou can also select a new folder to re-copy game data.");
        } else {
            statusText.setText("Penumbra: Overture game data required.");
            detailText.setText("Tap 'Select Game Data Folder' and choose the folder containing resources.cfg, config/, textures/, models/, and sounds/.");
        }
    }

    private void openFolderPicker() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        startActivityForResult(intent, REQ_OPEN_DOCUMENT_TREE);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQ_OPEN_DOCUMENT_TREE && resultCode == RESULT_OK && data != null) {
            Uri treeUri = data.getData();
            if (treeUri != null) {
                try {
                    getContentResolver().takePersistableUriPermission(
                            treeUri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
                } catch (SecurityException ignored) {
                }
                startCopyFromTree(treeUri);
            }
        }
    }

    private void startCopyFromTree(Uri treeUri) {
        isCopying = true;
        refreshUiState();
        statusText.setText("Copying game data into local storage...");
        detailText.setText("Preparing destination directory...");

        executor.execute(() -> {
            File destRoot = PenumbraBridge.getGameDataDir(this);
            AtomicInteger copiedCount = new AtomicInteger(0);
            try {
                if (!destRoot.exists()) {
                    destRoot.mkdirs();
                }
                PenumbraBridge.extractBundledCoreAssets(this);

                String rootDocId = DocumentsContract.getTreeDocumentId(treeUri);
                copyDocumentTreeRecursive(treeUri, rootDocId, destRoot, copiedCount);

                boolean valid = PenumbraBridge.hasValidGameData(this);
                runOnUiThread(() -> {
                    isCopying = false;
                    if (valid) {
                        statusText.setText("Copied " + copiedCount.get() + " files. Ready to play!");
                        detailText.setText("Data stored at: " + destRoot.getAbsolutePath());
                    } else {
                        statusText.setText("Copied " + copiedCount.get() + " files, but resources.cfg or config/ was not found.");
                        detailText.setText("Please select the Penumbra: Overture folder (e.g. 'redist') that directly contains resources.cfg and config/.");
                    }
                    launchButton.setEnabled(valid);
                    selectFolderButton.setEnabled(true);
                    progressBar.setVisibility(View.INVISIBLE);
                });
            } catch (Exception e) {
                Log.e(TAG, "Failed copying game data", e);
                runOnUiThread(() -> {
                    isCopying = false;
                    statusText.setText("Copy failed: " + e.getMessage());
                    detailText.setText("Please verify the folder and try again.");
                    refreshUiState();
                });
            }
        });
    }

    private void copyDocumentTreeRecursive(Uri treeUri, String parentDocId, File destDir, AtomicInteger copiedCount) throws IOException {
        Uri childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, parentDocId);
        String[] projection = new String[] {
                DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE
        };

        try (Cursor cursor = getContentResolver().query(childrenUri, projection, null, null, null)) {
            if (cursor == null) return;
            while (cursor.moveToNext()) {
                if (Thread.currentThread().isInterrupted()) return;
                String docId = cursor.getString(0);
                String name = cursor.getString(1);
                String mime = cursor.getString(2);
                if (name == null || name.isEmpty()) continue;

                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(mime)) {
                    File subDir = new File(destDir, name);
                    if (!subDir.exists()) {
                        subDir.mkdirs();
                    }
                    copyDocumentTreeRecursive(treeUri, docId, subDir, copiedCount);
                } else {
                    Uri docUri = DocumentsContract.buildDocumentUriUsingTree(treeUri, docId);
                    File outFile = new File(destDir, name);
                    copySingleFile(docUri, outFile);
                    int n = copiedCount.incrementAndGet();
                    if (n == 1 || n % 15 == 0) {
                        final String currentName = name;
                        final int countSnapshot = n;
                        runOnUiThread(() -> detailText.setText("Copied " + countSnapshot + " files (" + currentName + ")"));
                    }
                }
            }
        }
    }

    private void copySingleFile(Uri sourceUri, File destFile) throws IOException {
        File parent = destFile.getParentFile();
        if (parent != null && !parent.exists()) {
            parent.mkdirs();
        }
        try (InputStream in = getContentResolver().openInputStream(sourceUri);
             OutputStream out = new FileOutputStream(destFile)) {
            if (in == null) {
                throw new IOException("Cannot open " + sourceUri);
            }
            byte[] buffer = new byte[65536];
            int read;
            while ((read = in.read(buffer)) != -1) {
                out.write(buffer, 0, read);
            }
        }
    }

    private void launchGameAndFinish() {
        Intent gameIntent = new Intent(this, PenumbraGameActivity.class);
        startActivity(gameIntent);
        finish();
    }
}
