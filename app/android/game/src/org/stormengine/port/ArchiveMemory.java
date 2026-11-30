package org.stormengine.port;

import android.app.ActivityManager;
import android.content.Context;

/** What the archive reader may allocate on this device right now; read at the start of each archive operation. */
final class ArchiveMemory {
    private ArchiveMemory() {}

    static long bytes(Context context) {
        ActivityManager.MemoryInfo info = new ActivityManager.MemoryInfo();
        context.getSystemService(ActivityManager.class).getMemoryInfo(info);
        return ArchiveInstaller.memoryBudget(info.availMem, info.threshold);
    }
}
