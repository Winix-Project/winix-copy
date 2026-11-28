// SPDX-License-Identifier: GPL-3.0-or-later
// Read-only live probe, loaded with winixcopy-bridge-host on the desktop session bus.
import QtQuick
import QtQml.Models
import org.kde.taskmanager as TaskManager
import org.kde.plasma.private.taskmanager as TaskManagerApplet

QtObject {
    id: root
    property string report: "{}"
    property QtObject tasks: TaskManager.TasksModel {
        groupMode: TaskManager.TasksModel.GroupApplications
        groupInline: false
        groupingWindowTasksThreshold: -1
    }
    property QtObject rows: Instantiator {
        model: root.tasks
        delegate: QtObject {
            required property var model
            readonly property string appId: model.AppId || ""
            readonly property string caption: model.display || ""
            readonly property bool group: !!model.IsGroupParent
            readonly property int children: model.ChildCount || 0
            readonly property string launcher: String(model.LauncherUrlWithoutIcon || "")
        }
    }
    property QtObject badge: TaskManagerApplet.SmartLauncherItem {
        launcherUrl: "applications:org.winix.Explorer.desktop"
    }
    property Timer sample: Timer {
        interval: 200
        repeat: true
        running: true
        onTriggered: {
            const windows = [];
            for (let i = 0; i < root.rows.count; ++i) {
                const row = root.rows.objectAt(i);
                if (row.appId.toLowerCase().includes("winixexplorer") || row.appId.toLowerCase().includes("winix-copy"))
                    windows.push({appId: row.appId, caption: row.caption, group: row.group, children: row.children, launcher: row.launcher});
            }
            root.report = JSON.stringify({windows: windows, badgeVisible: root.badge.countVisible, badgeCount: root.badge.count});
        }
    }
}
