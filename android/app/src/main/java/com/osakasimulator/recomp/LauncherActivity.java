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
 * Start screen: imports the game data from a .zip picked with the system file picker,
 * then starts the native game (MainActivity). The game itself has no file-picker UI.
 */
public class LauncherActivity extends Activity {

    private static final int REQUEST_PICK_ZIP = 1;

    private File filesDir;
    private TextView statusView;
    private Button importButton;
    private Button playButton;
    private ProgressBar progress;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        filesDir = getExternalFilesDir(null);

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
        root.addView(importButton, matchWrap(dp(12)));

        playButton = new Button(this);
        playButton.setText("Jugar");
        playButton.setOnClickListener(v ->
                startActivity(new Intent(this, MainActivity.class)));
        root.addView(playButton, matchWrap(0));

        setContentView(root);
        refresh();
    }

    @Override
    protected void onResume() {
        super.onResume();
        // Coming back from the game (or after an import) the status may have changed.
        refresh();
    }

    private void refresh() {
        if (filesDir == null) {
            statusView.setText("No hay almacenamiento externo disponible; no se pueden guardar los datos.");
            importButton.setEnabled(false);
            playButton.setEnabled(false);
            return;
        }
        File dir = DataImporter.dataDir(filesDir);
        List<String> missing = DataImporter.missingFiles(dir);
        if (missing.isEmpty()) {
            statusView.setText("Datos del juego listos.\n\n" + dir.getAbsolutePath());
            playButton.setEnabled(true);
        } else if (!dir.exists()) {
            statusView.setText("Faltan los datos del juego.\n\n"
                    + "Importa un .zip que contenga la carpeta \"" + DataImporter.DATA_DIR_NAME + "\".");
            playButton.setEnabled(false);
        } else {
            statusView.setText("Datos incompletos: faltan " + missing.size()
                    + " archivos.\n\nImporta de nuevo el .zip original.");
            playButton.setEnabled(false);
        }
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
                refresh();
                if (result != null) {
                    showMessage("No se pudo importar", result);
                } else {
                    showMessage("Importación completa", "Los datos del juego se instalaron correctamente.");
                }
            });
        }, "osaka-import").start();
    }

    private void setBusy(boolean busy) {
        progress.setVisibility(busy ? View.VISIBLE : View.GONE);
        importButton.setEnabled(!busy);
        playButton.setEnabled(!busy && playButton.isEnabled());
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
