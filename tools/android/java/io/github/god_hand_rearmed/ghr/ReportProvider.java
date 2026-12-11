package io.github.god_hand_rearmed.ghr;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.FileNotFoundException;

// Hands the bug report zips (<play folder>/reports, BugReport) to the app the tester shares them with, read only, by
// content://<package>.reports/<name>: an app may not pass a file:// path to another since Android 7. No AndroidX here
// (no Gradle), so FileProvider's few lines are this.
public final class ReportProvider extends ContentProvider {
    static Uri uriFor(Context context, File zip) {
        return Uri.parse("content://" + context.getPackageName() + ".reports/" + Uri.encode(zip.getName()));
    }

    // Only a zip directly in the reports folder: no other file of the play folder, no ".." out of it.
    private File fileOf(Uri uri) throws FileNotFoundException {
        final String name = uri.getLastPathSegment();
        if (name == null || name.contains("/") || name.startsWith(".") || !name.endsWith(".zip"))
            throw new FileNotFoundException(String.valueOf(uri));
        final File file = new File(new File(SetupActivity.home(getContext()), "reports"), name);
        if (!file.isFile())
            throw new FileNotFoundException(String.valueOf(uri));
        return file;
    }

    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        return ParcelFileDescriptor.open(fileOf(uri), ParcelFileDescriptor.MODE_READ_ONLY);
    }

    @Override
    public String getType(Uri uri) {
        return "application/zip";
    }

    // The name and size the receiving app shows (Discord, Telegram, Gmail ask for them).
    @Override
    public Cursor query(Uri uri, String[] projection, String selection, String[] selectionArgs, String sortOrder) {
        final File file;
        try {
            file = fileOf(uri);
        } catch (FileNotFoundException e) {
            return null;
        }
        final String[] columns = projection != null ? projection : new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE};
        final MatrixCursor cursor = new MatrixCursor(columns, 1);
        final Object[] row = new Object[columns.length];
        for (int i = 0; i < columns.length; i++) {
            if (OpenableColumns.DISPLAY_NAME.equals(columns[i]))
                row[i] = file.getName();
            else if (OpenableColumns.SIZE.equals(columns[i]))
                row[i] = file.length();
        }
        cursor.addRow(row);
        return cursor;
    }

    @Override
    public Uri insert(Uri uri, ContentValues values) {
        throw new UnsupportedOperationException();
    }

    @Override
    public int delete(Uri uri, String selection, String[] selectionArgs) {
        throw new UnsupportedOperationException();
    }

    @Override
    public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) {
        throw new UnsupportedOperationException();
    }
}
