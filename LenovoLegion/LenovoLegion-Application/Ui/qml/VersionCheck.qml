// SPDX-License-Identifier: GPL-2.0
// The releases of the application, the daemon and the kernel modules loaded now (MODULES): another release than the
// application means that the system was not restarted after an update (the daemon and the kernel modules are loaded
// at the boot). A development build (0.0.0) and an older daemon without the versions are not compared.
import QtQuick
import LenovoLegion.Ui 1.0

Item {
    id: check

    DataSource {
        id: modules

        dataType: "MODULES"
    }

    function release(version) {
        const match = String(version ?? "").match(/^\d+\.\d+\.\d+/)
        return match !== null ? match[0] : ""
    }

    readonly property string application: release(appState.version)

    // What runs in another release, e.g. ["the daemon 2.21.0", "the kernel module lenovo_legion 2.21.0"]
    readonly property var others: {
        const result = []

        if (!appState.connected || modules.revision < 0 || application === "" || application === "0.0.0")
            return result

        const daemon = release(modules.value("daemon_version", modules.revision))

        if (daemon !== "" && daemon !== "0.0.0" && daemon !== application)
            result.push("the daemon " + daemon)

        for (const module of (modules.data("kernel_modules", modules.revision) ?? [])) {
            const loaded = release(module.version)

            if (loaded !== "" && loaded !== "0.0.0" && loaded !== application)
                result.push("the kernel module " + module.name + " " + loaded)
        }

        return result
    }

    readonly property bool   mismatch: others.length > 0
    readonly property string text: mismatch ? "Restart the system after the update: the application is " + application + ", "
                                              + others.join(", ") + " (the daemon and the kernel modules are loaded at the boot)."
                                            : ""
}
