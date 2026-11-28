// SPDX-License-Identifier: GPL-3.0-or-later
pragma ComponentBehavior: Bound
import QtQuick
import QtQml.Models
import org.kde.notificationmanager as NotificationManager
import "." as WinixCopy

QtObject {
    id: root
    readonly property bool active: bridge.active
    readonly property int count: jobs.count
    property QtObject bridge: WinixCopy.Bridge { liveJobs: root.jobs.activeJobsCount }
    property QtObject jobs: NotificationManager.Notifications {
        showNotifications: false
        showJobs: true
        showExpired: true
        showDismissed: true
        groupMode: NotificationManager.Notifications.GroupDisabled
    }
    property Instantiator delegates: Instantiator {
        model: root.jobs
        delegate: QtObject {
            id: entry
            required property int index
            required property var model
            // Keep the identity after the proxy row has started disappearing.
            property string key: ""
            readonly property var nativeJob: model.jobDetails
            // Retain the actual job when a proxy row/delegate is reconstructed.
            property var trackedJob: null
            onNativeJobChanged: if (nativeJob) trackedJob = nativeJob
            property bool wasRunning: model.jobState !== NotificationManager.Notifications.JobStateStopped
            property bool completedSent: false
            property bool published: false
            property bool ready: false
            readonly property int currentState: model.jobState
            onCurrentStateChanged: {
                if (!ready) return;
                if (currentState === NotificationManager.Notifications.JobStateStopped) {
                    if (root.active || published) completion.restart();
                    else { completedSent = true; wasRunning = false; }
                } else { wasRunning = true; send(); }
            }
            property Timer completion: Timer {
                interval: 80
                onTriggered: entry.send()
            }
            function send(finalResult) {
                const d = nativeJob;
                if (!ready || !d) return;
                const state = d.state;
                const stopped = state === NotificationManager.Notifications.JobStateStopped;
                if (stopped && completion.running && !finalResult) return;
                if (finalResult) completion.stop();
                if (!root.active && !(stopped && published)) {
                    if (stopped) { completedSent = true; wasRunning = false; }
                    return;
                }
                // Existing history is not reopened when WinixCopy is enabled.
                if (stopped && (!wasRunning || completedSent)) return;
                if (!stopped) wasRunning = true;
                bridge.publish(key, {
                    application: d.applicationName || "",
                    summary: d.summary || "File operation",
                    state: stopped ? "stopped" : (state === NotificationManager.Notifications.JobStateSuspended ? "paused" : "running"),
                    percentage: d.percentage || 0,
                    error: d.error || 0,
                    body: d.text || "",
                    suspendable: !!d.suspendable,
                    killable: !!d.killable,
                    processedBytes: d ? Number(d.processedBytes) : 0,
                    totalBytes: d ? Number(d.totalBytes) : 0,
                    processedFiles: d ? Number(d.processedFiles) : 0,
                    totalFiles: d ? Number(d.totalFiles) : 0,
                    speed: d ? Number(d.speed) : 0,
                    label1: d ? d.descriptionLabel1 : "",
                    value1: d ? d.descriptionValue1 : "",
                    label2: d ? d.descriptionLabel2 : "",
                    value2: d ? d.descriptionValue2 : "",
                    destination: d ? String(d.effectiveDestUrl) : ""
                });
                published = true;
                completedSent = stopped;
            }
            // A cancelled Job is deleted before the model's batched role
            // updates and our completion timer can run. Its own state signal
            // is synchronous and follows KDE setting the final error/text.
            property Connections nativeResult: Connections {
                target: entry.nativeJob
                function onStateChanged(state) {
                    if (state === NotificationManager.Notifications.JobStateStopped) entry.send(true);
                    else entry.send();
                }
            }
            property Timer tick: Timer {
                interval: 200
                repeat: true
                running: root.active && !entry.completedSent
                onTriggered: entry.send()
            }
            property Connections availability: Connections {
                target: root
                function onActiveChanged() { entry.send(); }
            }
            property Connections commands: Connections {
                target: bridge
                function onCommand(key, action) {
                    if (key !== entry.key || !root.active) return;
                    const i = root.jobs.index(entry.index, 0);
                    if (action === "pause") root.jobs.suspendJob(i);
                    else if (action === "resume") root.jobs.resumeJob(i);
                    else if (action === "cancel") root.jobs.killJob(i);
                }
            }
            Component.onCompleted: {
                key = String(model.notificationId);
                trackedJob = nativeJob;
                ready = true;
                Qt.callLater(function() { entry.send(); });
            }
            Component.onDestruction: {
                // A live job losing its proxy delegate is not an operation end.
                // The replacement delegate keeps the same native ID and log.
                if (trackedJob && trackedJob.state !== NotificationManager.Notifications.JobStateStopped) return;
                if (nativeJob && nativeJob.state === NotificationManager.Notifications.JobStateStopped) send(true);
                bridge.forget(key);
            }
        }
    }
}
