package fi.svxlink.client;

import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.sqlite.SQLiteDatabase;
import android.database.sqlite.SQLiteOpenHelper;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.regex.Pattern;

/** App-private metadata index and lifecycle for UUID-named history files. */
final class VoiceHistoryStore extends SQLiteOpenHelper {
    static final long MIN_QUOTA = 10_000_000L;
    static final long MAX_QUOTA = 2_000_000_000L;
    static final long DEFAULT_QUOTA = 100_000_000L;
    private static final Pattern FINAL_FILE = Pattern.compile("[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\\.opus");
    private static final Pattern PART_FILE = Pattern.compile("[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\\.opus\\.part");
    private static final Pattern SQLITE_FILE = Pattern.compile("voice-history\\.sqlite(?:-wal|-shm|-journal)?");
    private static final int DATABASE_VERSION = 2;

    static final class Turn {
        final String id, callsign, endpoint, path, direction;
        final long timestamp, duration, bytes;
        final boolean interrupted;

        Turn(String id, String callsign, String endpoint, String path, String direction,
             long timestamp, long duration, long bytes, boolean interrupted) {
            this.id = id; this.callsign = callsign; this.endpoint = endpoint; this.path = path;
            this.direction = direction; this.timestamp = timestamp; this.duration = duration;
            this.bytes = bytes; this.interrupted = interrupted;
        }
    }

    private final File directory;

    VoiceHistoryStore(Context context) { this(context, new File(context.getFilesDir(), "history")); }
    private VoiceHistoryStore(Context context, File dir) {
        super(context, new File(dir, "voice-history.sqlite").getAbsolutePath(), null, DATABASE_VERSION);
        directory = dir;
        if (!directory.exists() && !directory.mkdirs()) throw new IllegalStateException("Cannot create history directory");
    }

    File directory() { return directory; }
    @Override public void onCreate(SQLiteDatabase db) {
        db.execSQL("CREATE TABLE turns(id TEXT PRIMARY KEY,callsign TEXT,endpoint TEXT,path TEXT NOT NULL,direction TEXT NOT NULL,timestamp INTEGER NOT NULL,duration INTEGER NOT NULL,bytes INTEGER NOT NULL,interrupted INTEGER NOT NULL)");
        db.execSQL("CREATE INDEX turns_timestamp_id ON turns(timestamp,id)");
    }
    @Override public void onUpgrade(SQLiteDatabase db, int oldVersion, int newVersion) {
        if (oldVersion < 2) db.execSQL("CREATE INDEX IF NOT EXISTS turns_timestamp_id ON turns(timestamp,id)");
    }

    synchronized List<Turn> entries() {
        ArrayList<Turn> result = new ArrayList<Turn>();
        try (Cursor c = getReadableDatabase().rawQuery("SELECT id,callsign,endpoint,path,direction,timestamp,duration,bytes,interrupted FROM turns ORDER BY timestamp ASC,id ASC", null)) {
            while (c.moveToNext()) result.add(new Turn(c.getString(0), c.getString(1), c.getString(2), c.getString(3), c.getString(4), c.getLong(5), c.getLong(6), c.getLong(7), c.getInt(8) != 0));
        }
        return result;
    }

    synchronized void updateDuration(String id, long durationMillis) {
        if (!validId(id) || durationMillis <= 0) return;
        ContentValues values = new ContentValues();
        values.put("duration", durationMillis);
        getWritableDatabase().update("turns", values, "id=?", new String[]{id});
    }

    synchronized void updateMetadata(String id, String callsign, String endpoint) {
        if (!validId(id)) return;
        ContentValues values = new ContentValues();
        values.put("callsign", callsign); values.put("endpoint", endpoint);
        getWritableDatabase().update("turns", values, "id=?", new String[]{id});
    }

    synchronized void put(Turn turn) {
        if (!validId(turn.id) || !validFinalPath(turn.path)) throw new IllegalArgumentException("Invalid history identity");
        ContentValues values = new ContentValues();
        values.put("id", turn.id); values.put("callsign", turn.callsign); values.put("endpoint", turn.endpoint);
        values.put("path", turn.path); values.put("direction", turn.direction); values.put("timestamp", turn.timestamp);
        values.put("duration", turn.duration); values.put("bytes", turn.bytes); values.put("interrupted", turn.interrupted ? 1 : 0);
        getWritableDatabase().insertWithOnConflict("turns", null, values, SQLiteDatabase.CONFLICT_REPLACE);
    }

    synchronized boolean makeRoom(long incoming, long quota) {
        return makeRoomWithLedger(incoming, quota, totalBytes()) >= 0;
    }

    /** Reserves room using the service's packet ledger, avoiding a directory scan per Opus packet. */
    synchronized long makeRoomWithLedger(long incoming, long quota, long used) {
        quota = clampQuota(quota);
        if (incoming < 0 || used < 0) return -1;
        SQLiteDatabase db = getWritableDatabase();

        while (!HistoryRecordingPolicy.hasRoom(used, incoming, quota)) {
            String id = null, path = null;
            try (Cursor c = db.rawQuery("SELECT id,path FROM turns ORDER BY timestamp ASC,id ASC LIMIT 1", null)) {
                if (c.moveToFirst()) { id = c.getString(0); path = c.getString(1); }
            }
            if (id == null || !validId(id) || !validFinalPath(path)) return -1;
            File file = ownFinalFile(id, path);
            if (file == null) return -1;
            long fileBytes = file.isFile() ? file.length() : 0;
            if (file.exists() && !file.delete()) return -1;
            db.delete("turns", "id=?", new String[]{id});
            used = HistoryRecordingPolicy.subtractDeletedBytes(used, fileBytes);

        }
        return used;
    }

    synchronized void deleteAll() {
        SQLiteDatabase db = getWritableDatabase();
        db.beginTransaction();
        try {
            try (Cursor c = db.rawQuery("SELECT id,path FROM turns", null)) {
                while (c.moveToNext()) {
                    String id = c.getString(0), path = c.getString(1);
                    File file = validId(id) && validFinalPath(path) ? ownFinalFile(id, path) : null;
                    if (file != null) file.delete();
                }
            }
            db.delete("turns", null, null);
            File[] files = directory.listFiles();
            if (files != null) for (File file : files) if (isOwnedRecording(file)) file.delete();
            db.setTransactionSuccessful();
        } finally { db.endTransaction(); }
    }

    synchronized long totalBytes() {
        long total = 0;
        File[] files = directory.listFiles();
        if (files == null) return 0;
        for (File file : files) if (isOwnedRecording(file) || SQLITE_FILE.matcher(file.getName()).matches()) {
            long size = file.length();
            if (Long.MAX_VALUE - total < size) return Long.MAX_VALUE;
            total += size;
        }
        return total;
    }

    synchronized void recoverParts() {
        File[] files = directory.listFiles();
        if (files != null) for (File file : files) if (PART_FILE.matcher(file.getName()).matches()) file.delete();
    }

    File playbackFile(Turn turn) {
        if (turn == null || !validId(turn.id) || !validFinalPath(turn.path)) return null;
        File result = ownFinalFile(turn.id, turn.path);
        return result != null && result.isFile() ? result : null;
    }

    static long clampQuota(long value) { return Math.max(MIN_QUOTA, Math.min(MAX_QUOTA, value)); }
    private static boolean validId(String id) { return id != null && id.matches("[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}"); }
    private static boolean validFinalPath(String path) { return path != null && FINAL_FILE.matcher(path).matches(); }
    private static boolean isOwnedRecording(File file) { return FINAL_FILE.matcher(file.getName()).matches() || PART_FILE.matcher(file.getName()).matches(); }
    private File ownFinalFile(String id, String name) {
        if (!validId(id) || !validFinalPath(name) || !name.equals(id + ".opus")) return null;
        File file = new File(directory, name);
        try { return file.getCanonicalFile().getParentFile().equals(directory.getCanonicalFile()) ? file : null; }
        catch (IOException e) { return null; }
    }
}
