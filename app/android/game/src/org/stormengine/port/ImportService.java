package org.stormengine.port;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.graphics.drawable.Icon;
import android.os.Build;
import android.os.IBinder;
import android.os.PowerManager;
import android.util.Log;

import java.util.Arrays;
import java.util.Locale;

/**
 * Keeps the launcher's process in the foreground while {@link ImportCoordinator} imports or deletes the game, so
 * the work survives the player leaving the app; its notice shows the stage and progress and can cancel. The work
 * itself stays the coordinator's.
 */
public final class ImportService extends Service {
    private static final String TAG = "StormImport";
    private static final String CHANNEL = "game-import", CANCEL = "cancel";
    private static final int NOTIFICATION = 7303, RESULT_NOTIFICATION = 7304;

    private ImportCoordinator imports;
    private PowerManager.WakeLock wakeLock;
    private MenuText words;
    private Object[] shown;

    /** The running operation is a deletion: its result notice keeps the deletion's title. */
    private boolean deleting;

    /** The player cancelled from the notice itself: the cancel needs no notice of its own. */
    private boolean cancelledHere;

    /** Called by the coordinator on the main thread when an operation starts. */
    static void start(Context context) {
        try {
            context.startForegroundService(new Intent(context, ImportService.class));
        } catch (IllegalStateException refused) {
            // Android 12+ refuses a foreground start from the background (a start queued behind the
            // recovery
            // while the player left): the operation runs, but only as long as the process lives.
            Log.e(
                    TAG,
                    "The import runs without its foreground service: it stops if the app is closed",
                    refused);
        }
    }

    /** The screen shows the result itself: the notice of a result reached in the background goes. */
    static void forgetResult(Context context) {
        context.getSystemService(NotificationManager.class).cancel(RESULT_NOTIFICATION);
    }

    @Override
    public void onCreate() {
        super.onCreate();
        imports = ImportCoordinator.get(this);
        words = new MenuText(this, MenuText.appLanguage(this));
        getSystemService(NotificationManager.class)
                .createNotificationChannel(
                        new NotificationChannel(
                                CHANNEL,
                                words.get("host.import_title"),
                                NotificationManager.IMPORTANCE_LOW));
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent != null && CANCEL.equals(intent.getAction())) {
            Log.i(TAG, "Cancel from the notification");
            cancelledHere = true;
            imports.cancel();
            return START_NOT_STICKY;
        }
        shown = null;
        cancelledHere = false;
        Notification notice = progress(imports.snapshot());
        if (Build.VERSION.SDK_INT >= 29)
            startForeground(NOTIFICATION, notice, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
        else startForeground(NOTIFICATION, notice);
        if (wakeLock == null) {
            wakeLock =
                    getSystemService(PowerManager.class)
                            .newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "seawolves:game-import");
            // Android's own limit of a dataSync foreground service is 6 hours a day (onTimeout).
            wakeLock.acquire(6L * 60 * 60 * 1000);
        }
        imports.serve(this::changed);
        return START_NOT_STICKY;
    }

    private void changed() {
        ImportCoordinator.Snapshot snapshot = imports.snapshot();
        if (snapshot.busy) {
            Notification notice = progress(snapshot);
            if (notice != null)
                getSystemService(NotificationManager.class).notify(NOTIFICATION, notice);
            return;
        }
        if (!snapshot.resultKey.isEmpty()
                && !imports.watched()
                && !(cancelledHere && snapshot.resultKey.equals("import_cancelled")))
            getSystemService(NotificationManager.class)
                    .notify(RESULT_NOTIFICATION, result(snapshot));
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
    }

    /** The ongoing notice of `snapshot`, or null when it says what the shown one says. */
    private Notification progress(ImportCoordinator.Snapshot snapshot) {
        deleting = snapshot.stage == ResourceImporter.Stage.DELETING;
        String operation = words.get(deleting ? "launcher.title_setup" : "host.import_title");
        // The collapsed notice hides the text under a progress bar, so the percent is in the title
        // too.
        int permille =
                snapshot.totalBytes > 0 && snapshot.bytes <= snapshot.totalBytes
                        ? (int) (snapshot.bytes * 1000 / snapshot.totalBytes)
                        : -1;
        String percent = String.valueOf(permille / 10);
        String title;
        if (snapshot.cancelling) title = words.get("launcher.cancelling");
        else if (!snapshot.choices.isEmpty()) title = words.get("launcher.title_choose");
        else if (snapshot.passwordFor != null) title = words.get("launcher.password_title");
        else
            title =
                    words.get(
                            "launcher.stage."
                                    + (snapshot.stage == null
                                            ? "reading"
                                            : snapshot.stage.name().toLowerCase(Locale.ROOT)));
        if (permille >= 0) title = words.format("launcher.stage_percent", title, percent);
        String text =
                permille >= 0
                        ? words.format(
                                "launcher.progress_of",
                                percent,
                                DownloadWords.size(words, snapshot.bytes),
                                DownloadWords.size(words, snapshot.totalBytes))
                        : snapshot.bytes > 0 ? DownloadWords.size(words, snapshot.bytes) : null;
        Object[] content = {title, text, permille, snapshot.canCancel, operation};
        if (Arrays.equals(content, shown)) return null;
        shown = content;
        Notification.Builder builder =
                new Notification.Builder(this, CHANNEL)
                        .setSmallIcon(R.drawable.ic_notification_import)
                        .setSubText(operation)
                        .setContentTitle(title)
                        .setContentText(text)
                        .setContentIntent(openLauncher())
                        .setOngoing(true)
                        .setOnlyAlertOnce(true)
                        .setProgress(1000, Math.max(0, permille), permille < 0);
        if (snapshot.canCancel)
            builder.addAction(
                    new Notification.Action.Builder(
                                    (Icon) null,
                                    words.get("common.cancel"),
                                    PendingIntent.getService(
                                            this,
                                            1,
                                            new Intent(this, ImportService.class).setAction(CANCEL),
                                            PendingIntent.FLAG_UPDATE_CURRENT
                                                    | PendingIntent.FLAG_IMMUTABLE))
                            .build());
        return builder.build();
    }

    /** The result the launcher would show, as the screen says it (launcher.result.*), detail included. */
    private Notification result(ImportCoordinator.Snapshot snapshot) {
        // The screen's form with sizes needs its number formatting; the notice says the short form.
        String key =
                snapshot.resultKey.equals("import_no_space_need")
                        ? "import_no_space"
                        : snapshot.resultKey;
        String detail =
                snapshot.resultArgs.length > 0 && snapshot.resultArgs[0] instanceof String
                        ? (String) snapshot.resultArgs[0]
                        : "";
        String text = words.format("launcher.result." + key, detail).trim();
        return new Notification.Builder(this, CHANNEL)
                .setSmallIcon(R.drawable.ic_notification_import)
                .setContentTitle(words.get(deleting ? "launcher.title_setup" : "host.import_title"))
                .setContentText(text)
                .setStyle(new Notification.BigTextStyle().bigText(text))
                .setContentIntent(openLauncher())
                .setAutoCancel(true)
                .build();
    }

    /** As the home screen's icon: brings the app's task back (LauncherEntry). */
    private PendingIntent openLauncher() {
        Intent open = getPackageManager().getLaunchIntentForPackage(getPackageName());
        return PendingIntent.getActivity(
                this, 0, open, PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
    }

    @Override
    public void onTimeout(int startId, int foregroundServiceType) {
        Log.e(TAG, "Android ended the import's foreground time: cancelling the import");
        imports.cancel();
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
    }

    @Override
    public void onDestroy() {
        imports.serve(null);
        if (wakeLock != null && wakeLock.isHeld()) wakeLock.release();
        super.onDestroy();
    }
}
