// SPDX-License-Identifier: GPL-2.0
// The versions of the application, the daemon and the kernel modules loaded now (MODULES): another version than the
// application means that the system was not restarted after an update (the daemon and the kernel modules are loaded
// at the boot). The whole versions are compared (2.34.0.beta.5 is not 2.34.0.beta.6); a daemon or a kernel module of
// a development build (0.0.0, 2.34.0.beta.5.r10.g3b41e65) is another version too. A development build of the
// application (0.0.0) and an older daemon without the versions are not compared.
import QtQuick
import LenovoLegion.Ui 1.0

Item {
    id: check

    DataSource {
        id: modules

        dataType: "MODULES"
    }

    function release(version) {
        return String(version ?? "").trim()
    }

    // The version for the user: a development build is named so
    function shown(version) {
        return version === "0.0.0" ? "(a development build)" : version
    }

    readonly property string application: release(appState.version)

    // What runs in another version, e.g. ["the daemon 2.21.0", "the kernel module lenovo_legion 2.21.0"]
    readonly property var others: {
        const result = []

        if (!appState.connected || modules.revision < 0 || application === "" || application === "0.0.0")
            return result

        const daemon = release(modules.value("daemon_version", modules.revision))

        if (daemon !== "" && daemon !== application)
            result.push("the daemon " + shown(daemon))

        for (const module of (modules.data("kernel_modules", modules.revision) ?? [])) {
            const loaded = release(module.version)

            if (loaded !== "" && loaded !== application)
                result.push("the kernel module " + module.name + " " + shown(loaded))
        }

        return result
    }

    readonly property bool   mismatch: others.length > 0
    readonly property string text: mismatch ? "Restart the system after the update: the application is " + application + ", "
                                              + others.join(", ") + " (the daemon and the kernel modules are loaded at the boot)."
                                            : ""
}
