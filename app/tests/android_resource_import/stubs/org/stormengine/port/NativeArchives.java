package org.stormengine.port;

/** The archive reader as ResourceImporter uses it: tree removal only (HostTreeRemoval). */
final class NativeArchives {
    private NativeArchives() {}

    static final class Result {
        final int status;
        final String error;

        Result(String[] scripted) {
            status = Integer.parseInt(scripted[0]);
            error = scripted[1];
        }
    }

    static Result removeTree(String path) {
        return new Result(HostTreeRemoval.removeTree(path));
    }
}
