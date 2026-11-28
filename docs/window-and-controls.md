# Window behavior and controls

This guide retains the detailed progress-window behavior behind the shorter product README. KDE and the originating application own file operations and native controls.

## Closing, hiding and completion

The title-bar close button, Escape and a window-manager close request ask KDE to cancel all displayed active operations. Cards remain until the native result/removal arrives; closing the viewer is not a pause or hide action. Minimize and the explicit D-Bus Hide method keep operations running. Closing an idle window hides it, and the resident viewer remains available for later jobs.

A newly reported operation reveals the shared window, restores it from minimization and requests activation. Updates to an existing operation respect minimize/hide choices. Successful completion normally disappears after 2.5 seconds. The automatic-close preference can retain successful cards, including when another operation starts. Open logs postpone dismissal until closed or their card is dismissed.

Running progress reaching 100%, a paused job or an unconfirmed result is not presented as confirmed success. Native errors retain their wording. User-requested cancellation disappears when KDE ends its progress; its database remains on disk.

## Capacity and native fallback

Up to 128 cards can be represented. A finished card can make room for a new job; active jobs are never displaced. If every slot is active, or the viewer rejects/times out on a bridge update, the bridge restores native Plasma progress and hides an incomplete viewer presentation.

While enabled, recovery retries after 1.5 seconds and resumes presentation when the viewer responds and the active native count fits. Explicit disabling stops recovery. Late replies from earlier attempts are ignored. Operation cards retain observed timing, speed history, estimates and log/view choices through a temporary outage; no file operation is restarted.

The status JSON reports nativeFallback. The session journal records the reason and recovery. Exact native log bindings remain separate from progress presentation.

## Geometry and logs

A normal single expanded operation uses a 450 × 366 logical-pixel frame; compact mode uses 450 × 168 when it fits the screen. Automatic fitting is capped to 80% of the display work area. Taller content scrolls internally, with the title fixed and the scrollbar gutter added within screen limits.

Each log begins with a 220-pixel preferred height and a 160-pixel minimum. Its lower resize edge supports dragging and keyboard input. Enlarging the window distributes extra space among open logs; resizing one log preserves the other displayed log heights. Logs have their own row/column scrolling.

Without logs, the height follows actual upper content. Closing the last open log restores fitted height when possible, including from maximization. Manual sizing can use the available work area; the 80% bound applies to automatic fitting. Selected width is retained during the session. See [the detailed log guide](file-logs.md).

## Appearance and title bar

Dark is the default; System follows native palette/status roles. Open windows and logs update live when the shared appearance setting changes. The bundled runtime supplies this behavior without a separately installed color SDK.

The optional Explorer settings page exposes **Use Winix-style** under Winix Copy. Disable it to use the desktop's native title bar. This preference is independent of Explorer's own title bar. Apply/OK updates a supported running viewer; Cancel discards a draft and Restore Defaults stages the enabled choice.

A single compact operation has fixed size. Opening logs or reaching content overflow enables resizing/maximization. The compositor controls native button appearance and may retain a maximize button even when a request must be restored to fitted size.

For command configuration:

```sh
winix-copy --configure-window '{"autoClose":false}' --background
winix-copy --configure-window '{"windowsStyleTitleBar":false}' --background
winix-copy --status
```

Window preference requests use ConfigureWindowV2; an old resident viewer that does not understand the choice reports that it needs updating/restarting. Restart only while idle to load newly installed code. Changes to supported live preferences preserve jobs and logs.

## Verification scope

Existing window-preferences, automatic-close, native-duration, native-presentation-recovery, native-capacity-fallback and UI suites cover these behaviors with their documented prerequisites. This guide does not imply those runtime checks were rerun for a documentation change.
