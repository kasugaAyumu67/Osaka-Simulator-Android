package com.osakasimulator.recomp;

import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/**
 * Imports the original game folder ("Osaka Simulator FINAL") from a .zip archive.
 *
 * Pure Java on purpose (no Android APIs) so the logic can be tested on a desktop JVM.
 * The ZIP may contain the game folder at its root or inside one wrapper folder; the
 * folder that holds every required archive is detected and moved to the data directory.
 */
public final class DataImporter {

    /** Folder name the native game expects inside the app's external files directory. */
    public static final String DATA_DIR_NAME = "Osaka Simulator FINAL";

    /** Archives the native game loads (relative to the data directory). */
    public static final String[] REQUIRED_FILES = {
            "model/model00.bin", "model/model01.bin", "model/model02.bin",
            "model/model03.bin", "model/model04.bin",
            "animation/animation00.bin", "animation/animation01.bin",
            "animation/animation02.bin", "animation/animation03.bin",
            "clipper/clipper00.bin",
            "sound/sound00.bin", "sound/sound01.bin",
            "model/texture00.bin", "model/texture01.bin", "model/texture02.bin",
            "model/texture03.bin", "model/texture04.bin",
    };

    /** How deep to look for the game folder inside the archive. */
    private static final int MAX_SEARCH_DEPTH = 3;

    private static final String STAGING_DIR_NAME = ".import_tmp";

    private DataImporter() {}

    /** Error that carries a message suitable for showing to the user. */
    public static final class ImportException extends IOException {
        public ImportException(String message) {
            super(message);
        }
    }

    /** Final game folder for the given app files directory (same path the native code uses). */
    public static File dataDir(File externalFilesDir) {
        return new File(externalFilesDir, DATA_DIR_NAME);
    }

    /** Required files that are absent from {@code dir}. Empty list means the folder is complete. */
    public static List<String> missingFiles(File dir) {
        List<String> missing = new ArrayList<>();
        for (String rel : REQUIRED_FILES) {
            File f = new File(dir, rel);
            if (!f.isFile() || f.length() == 0L) {
                missing.add(rel);
            }
        }
        return missing;
    }

    /**
     * Reads a ZIP from {@code zipStream} and installs the game folder into
     * {@code externalFilesDir/Osaka Simulator FINAL}, replacing any previous copy.
     * On failure the previous installation is left untouched.
     */
    public static void importZip(InputStream zipStream, File externalFilesDir) throws IOException {
        if (!externalFilesDir.isDirectory() && !externalFilesDir.mkdirs()) {
            throw new ImportException("No se pudo crear la carpeta de datos.");
        }
        File staging = new File(externalFilesDir, STAGING_DIR_NAME);
        deleteRecursive(staging);
        if (!staging.mkdirs()) {
            throw new ImportException("No se pudo preparar la importación.");
        }
        try {
            extract(zipStream, staging);

            List<File> candidates = listCandidates(staging);
            File root = null;
            File closest = staging;
            for (File dir : candidates) {
                if (missingFiles(dir).isEmpty()) {
                    root = dir;
                    break;
                }
                if (missingFiles(dir).size() < missingFiles(closest).size()) {
                    closest = dir;
                }
            }
            if (root == null) {
                throw new ImportException(
                        "El ZIP no contiene los datos del juego. Faltan archivos como: "
                                + summarize(missingFiles(closest)));
            }

            File target = dataDir(externalFilesDir);
            deleteRecursive(target);
            if (!root.renameTo(target)) {
                throw new ImportException("No se pudo instalar los datos en la carpeta del juego.");
            }
        } finally {
            deleteRecursive(staging);
        }
    }

    // ---------------------------------------------------------------- extraction

    private static void extract(InputStream zipStream, File destination) throws IOException {
        String destinationPath = destination.getCanonicalPath() + File.separator;
        try (ZipInputStream zin = new ZipInputStream(new BufferedInputStream(zipStream))) {
            ZipEntry entry;
            while ((entry = zin.getNextEntry()) != null) {
                String name = entry.getName().replace('\\', '/');
                if (name.isEmpty() || name.startsWith("/") || name.contains(":")) {
                    throw new ImportException("El ZIP contiene una ruta no válida: " + entry.getName());
                }
                File out = new File(destination, name);
                // Zip-slip guard: every entry must stay inside the staging folder.
                if (!out.getCanonicalPath().startsWith(destinationPath)) {
                    throw new ImportException("El ZIP contiene una ruta no válida: " + entry.getName());
                }
                if (entry.isDirectory()) {
                    if (!out.isDirectory() && !out.mkdirs()) {
                        throw new IOException("No se pudo crear " + out);
                    }
                    continue;
                }
                File parent = out.getParentFile();
                if (parent != null && !parent.isDirectory() && !parent.mkdirs()) {
                    throw new IOException("No se pudo crear " + parent);
                }
                try (OutputStream os = new FileOutputStream(out)) {
                    byte[] buffer = new byte[64 * 1024];
                    int n;
                    while ((n = zin.read(buffer)) > 0) {
                        os.write(buffer, 0, n);
                    }
                }
                zin.closeEntry();
            }
        }
    }

    /**
     * Folders to check for the game data: {@code staging} itself and its subfolders
     * (breadth first, up to MAX_SEARCH_DEPTH levels).
     */
    private static List<File> listCandidates(File staging) {
        List<File> result = new ArrayList<>();
        List<File> level = new ArrayList<>();
        level.add(staging);
        for (int depth = 0; depth <= MAX_SEARCH_DEPTH && !level.isEmpty(); depth++) {
            List<File> next = new ArrayList<>();
            for (File dir : level) {
                result.add(dir);
                File[] children = dir.listFiles();
                if (children != null) {
                    for (File child : children) {
                        if (child.isDirectory()) {
                            next.add(child);
                        }
                    }
                }
            }
            level = next;
        }
        return result;
    }

    /** Short description of a list of missing files, for the error dialog. */
    private static String summarize(List<String> missing) {
        int shown = Math.min(3, missing.size());
        return String.join(", ", missing.subList(0, shown))
                + (missing.size() > shown ? " y " + (missing.size() - shown) + " más" : "");
    }

    static void deleteRecursive(File file) {
        if (!file.exists()) {
            return;
        }
        if (file.isDirectory()) {
            File[] children = file.listFiles();
            if (children != null) {
                for (File child : children) {
                    deleteRecursive(child);
                }
            }
        }
        //noinspection ResultOfMethodCallIgnored
        file.delete();
    }
}
