package com.osakasimulator.recomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.util.List;

/**
 * Setup screen, shown only until the game data is installed. Once the .zip is imported the
 * game starts right away, and every later launch of the app goes straight to the game
 * (MainActivity) without showing this screen again.
 */
public class LauncherActivity extends Activity {

    private static final int REQUEST_PICK_ZIP = 1;

    private File filesDir;
    private TextView statusView;
    private Button importButton;
    private ProgressBar progress;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        filesDir = getExternalFilesDir(null);

        // Data already installed: skip the setup screen entirely.
        if (isDataReady()) {
            startGame();
            return;
        }

        int pad = dp(24);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER_HORIZONTAL);
        root.setPadding(pad, pad, pad, pad);

        TextView title = new TextView(this);
        title.setText("Osaka Simulator");
        title.setTextSize(24);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setGravity(Gravity.CENTER);
        root.addView(title, matchWrap(dp(16)));

        statusView = new TextView(this);
        statusView.setTextSize(15);
        statusView.setGravity(Gravity.CENTER);
        root.addView(statusView, matchWrap(dp(24)));

        progress = new ProgressBar(this);
        progress.setIndeterminate(true);
        progress.setVisibility(View.GONE);
        root.addView(progress, matchWrap(dp(16)));

        importButton = new Button(this);
        importButton.setText("Importar datos (.zip)");
        importButton.setOnClickListener(v -> pickZip());
        root.addView(importButton, matchWrap(0));

        setContentView(root);
        refresh();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (statusView != null && !isDataReady()) {
            refresh();
        }
    }

    private boolean isDataReady() {
        if (filesDir == null) {
            return false;
        }
        return DataImporter.missingFiles(DataImporter.dataDir(filesDir)).isEmpty();
    }

    private void refresh() {
        if (filesDir == null) {
            statusView.setText("No hay almacenamiento externo disponible; no se pueden guardar los datos.");
            importButton.setEnabled(false);
            return;
        }
        File dir = DataImporter.dataDir(filesDir);
        List<String> missing = DataImporter.missingFiles(dir);
        if (!dir.exists()) {
            statusView.setText("Faltan los datos del juego.\n\n"
                    + "Importa un .zip que contenga la carpeta \"" + DataImporter.DATA_DIR_NAME + "\".");
        } else {
            statusView.setText("Datos incompletos: faltan " + missing.size()
                    + " archivos.\n\nImporta de nuevo el .zip original.");
        }
        importButton.setEnabled(true);
    }

    private void pickZip() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("application/zip");
        intent.putExtra(Intent.EXTRA_MIME_TYPES,
                new String[] { "application/zip", "application/x-zip-compressed" });
        startActivityForResult(intent, REQUEST_PICK_ZIP);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQUEST_PICK_ZIP && resultCode == RESULT_OK
                && data != null && data.getData() != null) {
            importFrom(data.getData());
        }
    }

    private void importFrom(Uri uri) {
        setBusy(true);
        statusView.setText("Importando datos… no cierres la app.");
        final File target = filesDir;
        new Thread(() -> {
            String error = null;
            try (InputStream in = getContentResolver().openInputStream(uri)) {
                if (in == null) {
                    throw new IOException("No se pudo abrir el archivo seleccionado.");
                }
                DataImporter.importZip(in, target);
            } catch (IOException | RuntimeException e) {
                error = e.getMessage() != null ? e.getMessage() : "Error desconocido al importar.";
            }
            final String result = error;
            runOnUiThread(() -> {
                if (isFinishing()) {
                    return;
                }
                setBusy(false);
                if (result != null) {
                    refresh();
                    showMessage("No se pudo importar", result);
                } else {
                    // Installed: this is the only time the setup screen is needed.
                    startGame();
                }
            });
        }, "osaka-import").start();
    }

    // Opens the game and closes the setup screen, so it is never in the back stack.
    private void startGame() {
        startActivity(new Intent(this, MainActivity.class));
        finish();
    }

    private void setBusy(boolean busy) {
        progress.setVisibility(busy ? View.VISIBLE : View.GONE);
        importButton.setEnabled(!busy);
    }

    private void showMessage(String title, String message) {
        new AlertDialog.Builder(this)
                .setTitle(title)
                .setMessage(message)
                .setPositiveButton("OK", null)
                .show();
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private LinearLayout.LayoutParams matchWrap(int bottomMargin) {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.bottomMargin = bottomMargin;
        return lp;
    }
}
