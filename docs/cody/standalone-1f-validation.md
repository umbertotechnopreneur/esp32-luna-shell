> **File name** `standalone-1f-validation.md`<br>
> **Full path** `E:\Cody\worktrees\codi-standalone\docs\cody\standalone-1f-validation.md`<br>
> **Path relative to the repository root** `docs/cody/standalone-1f-validation.md`

# Cody Standalone 1F acceptance protocol

Target the Waveshare 1.75C with the Cody Standalone wake-word profile. Use a fixed build revision for each comparison.

| Track | Host evidence | Evidence to collect on the 1.75C |
| --- | --- | --- |
| Sofì | Fresh, stale and ignored synthetic detector events. One call per accepted wake. Recent lead-in and post-wake PCM reach the simulated session. | Recognition of the Italian **Sofì** pronunciation and the trained **Sophia** pronunciation, false wakes, retained first word and response latency. |
| Echo and interruption | Native mixer and coordinator receive simulated post-AFE classifications. Short noise stays below the interruption threshold, a sustained correction reaches the replacement session, and End closes it. The AFE harness simulates worker coordination. | Acoustic echo, false cuts, clarity of the correction and the audible tail after a cut at different volumes. |
| Autonomy | The production endurance recorder receives synthetic power transitions and runs its readback checks. | Battery-only liveness and, when a suitable meter is available, energy used by different workloads. |

~~~mermaid
flowchart LR
    subgraph Board["Physical 1.75C measurements"]
        Mic["Room and microphones"]
        AFE["Wake detector and acoustic echo cancellation"]
        PMU["Battery and USB power observations"]
        Mic -->|"Captured samples"| AFE
    end
    subgraph Shared["Production code exercised at host boundaries"]
        Voice["Live coordinator and display"]
        Mix["Speaker mixer"]
        Battery["Endurance recorder and readback"]
    end
    AFE -->|"Wake event and classified PCM"| Voice
    Voice -->|"Response PCM"| Mix
    Mix -->|"Played PCM reference in firmware"| AFE
    PMU -->|"Power-source observations"| Battery
    Sim["Simulator fixtures"] -.->|"Synthetic wake and PCM"| Voice
    Sim -.->|"Synthetic power observations"| Battery
~~~

## Physical setup

Record the Git revision, build mode, board and cell identifier, displayed charge, room temperature, Wi-Fi signal and configuration, brightness, Sounds, quiet hours, output volume and Sofia setting. Use fixed distances and the same test phrases. The Debug build keeps the approved key until restart. Check key availability after any reboot used in the protocol.

Use an external recorder that can see the display and hear the room to measure timing. Keep USB disconnected during the autonomy runs. Run serial diagnostics separately when USB is needed.

## Sofì and the first word

The setting reads **Sofia**. The existing model is trained for **Sophia**. Use separate scores for the trained pronunciation and the Italian **Sofì** pronunciation. Keep the precise pronunciation and room conditions consistent within each set.

| Case | Physical trial | Measure |
| --- | --- | --- |
| S1 | With Sofia On and Home visible, say **“Sofì, traduci castagna in inglese”** in one breath. Try twenty times at 0.5 m and ten times at 1 m in a quiet room. Repeat using the trained pronunciation. | Hits, misses, retained first word and time from cue onset to first intelligible reply audio. |
| S2 | Try five utterances per pronunciation from settled software standby on an available network, and five when Wi-Fi needs to reconnect. | Wake-to-Listening and wake-to-first-audio for each condition. Track the warm and cold cases independently. |
| S3 | s’s own sounds without the cue. With Sofia Off, repeat the wake phrases, then start Live by touch. | False wakes per observation window, unsolicited calls and manual availability. |
| S4 | End the current call, wait for Home and give one new cue. Repeat ten times. | One call per accepted new cue and no old response after End. |

Use the same recording to mark cue onset, command end, first Listening frame and first intelligible reply audio. Score first-word retention from the observed transcript or the answer to the distinctive command. Mark unobservable cases separately. Report counts, medians and worst observed latencies. For comparable latency samples, also report P95 when the sample size supports it. The roadmap's initial tuning targets are 19 of 20 detections for the short form in quiet and response P95 below 3 s with warm Wi-Fi or 6 s from cold radio, measured from command end. [Engineering targets](standalone-voice-design.md#measuring-phase-one-on-the-device)

## Echo and double talk

Use 25%, 50% and 75% output volume with the talker 0.5 m from the board. Keep room, distance and input gain fixed. Ask for the same long answer and repeat ten times per volume and case.

| Case | Physical trial | Measure |
| --- | --- | --- |
| E1 | Let Cody talk uninterrupted, then repeat with a short disturbance away from the microphone. | False cuts or additional calls. Identify the stimulus for each occurrence. |
| E2 | While Cody speaks, say **“Anzi, quindici minuti”**. When it resumes, say **“Anzi, venti minuti”**. | Successful corrections, first words retained, and duration from speech onset to the last audible sample of the previous reply. |
| E3 | Tap **Interrupt** and then **End** during **Keep speaking**. Repeat with End held across the reconnect. | Time from release to silence, return to Home and late audio or a reopened call. |

The host check supplies classifications at the coordinator input. On the board, listen for surviving echo and score it separately from missed corrections. The roadmap's initial 150 ms target starts at confirmed detection. Use that metric only when the detection timestamp is available and synchronized, alongside the onset-to-cut measurement. Report attenuation in dB only if synchronized reference and microphone recordings are available from the same trial.

~~~mermaid
sequenceDiagram
    participant Rec as External recorder
    participant Cody as Cody speaker and display
    participant User as Tester
    Cody-->>Rec: Original answer is audible
    User->>Cody: Speaks or releases End
    User-->>Rec: Mark correction onset or release
    Cody-->>Rec: Last audible sample of the old answer
    Cody-->>Rec: First new reply or quiet Home
~~~

## Autonomy and return to idle

Start each comparison with the same cell at comparable charge and temperature. Keep display, volume, quiet hours and Wi-Fi conditions the same. Run through one day/night cycle or to the agreed battery endpoint. Record the actual stop reason when observable.

| Case | Profile | Record |
| --- | --- | --- |
| B0 | Idle with Sofia **Off** and one manual wake at a fixed time. | Last committed battery-only liveness, power-source gaps and display state. |
| B1 | Repeat B0 with Sofia **On**, using the same manual wake. | B0 fields and the difference in liveness or average power if measured. |
| B2 | Repeat B1 with a fixed schedule of 50 Live calls. Keep prompts, turn durations and intervals comparable. | B1 fields, call count, time in calls, return to Home and audio or memory that fails to return to idle. |

For an authorized read after the run, use the confirmed port. This example uses COM7.

~~~powershell
.\scripts\device.ps1 endurance-read -Port COM7 -OutputPath artifacts/serial/cody-standalone-1f-endurance.json
~~~

Identify the current or previous record for the unplugged session. Collect `liveness_lower_bound_ms`, `source_gaps`, session disposition and first-wake status. Reconnecting USB for readback may close a battery-only session. The last successful checkpoint is a lower bound on liveness. If the endpoint was unobserved, report the result as **at least** that duration. Report energy in Wh only when battery-side energy was measured. [Battery-only recorder and USB readback](../bsp/services/power-management.md#battery-only-runtime-recording)

## Host checks

~~~powershell
.\scripts\device.ps1 generate -Generator cody-simulator-graphics -ToolArguments @('--device-runtime','--standalone')
.\scripts\device.ps1 check -Check cody-standalone-1f
.\scripts\device.ps1 check -Check voice-afe-lifecycle
.\scripts\device.ps1 check -Check battery-endurance
~~~

## Closeout

After the 50-call profile, confirm a fresh Live call and an offline local phrase. Compare free internal RAM, the largest free internal block and available PSRAM after boot and after settling on the same Home screen. Record duplicate calls, stale playback, missed first words and audio or standby failures with their case IDs. Keep acoustic and battery outcomes pending until measured on the board. [Standalone roadmap](standalone-voice-design.md) · [Wake-word behavior](../bsp/services/wake-on-word.md)

---

> **File name** `standalone-1f-validation.md`<br>
> **Full path** `E:\Cody\worktrees\codi-standalone\docs\cody\standalone-1f-validation.md`<br>
> **Path relative to the repository root** `docs/cody/standalone-1f-validation.md`
