package org.stormengine.port;

import java.io.File;
import java.io.IOException;

/** Publishes each import as one folder (the slot itself), freed first: a check of the import reads its result in one place. */
public final class SlotPublication implements ResourceImporter.Publication {
    private final File slot;

    public SlotPublication(File slot) {
        this.slot = slot;
    }

    @Override
    public File place(File copy) throws IOException {
        ResourceImporter.deleteTree(slot);
        return slot;
    }

    @Override
    public void published(File place) {}
}
