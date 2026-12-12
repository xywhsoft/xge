# Win32 FileDialog real-volume acceptance

Use an existing Windows SDK build (`xge.dll` and `xge.lib` from the same build)
and MinGW `gcc` on PATH. Run from an interactive PowerShell console in the
checkout. The runner builds against the supplied SDK and prints the executable
and DLL hashes. Build artifacts go to a fresh directory under local `TEMP`.

## Fixture and session

- Provide a pre-existing, disposable directory directly under a managed SMB
  share or a removable drive. Its name must start with `xui-file-dialog-` and
  have a suffix. Use ASCII letters, digits, `_` or `-` for share and directory
  names. Do not supply a drive/share root, extended path, or trailing slash.
- The root must contain only a plain directory `child`, which must contain only
  a zero-byte regular file `before.txt`. Do not use reparse points, mount
  directories, DFS, offline caching, aliases, or concurrent fixture writers.
  For SMB use a real remote server and an existing dedicated test share. A
  mapped drive must be an existing mapping to the root of that share.
- `-IsolatedAccount` attests that the test session has ordinary local system
  known folders (no remote redirections, including via junctions) and no other
  network mappings or removable media. FileDialog may populate its ordinary
  Places list. The runner checks configured folder paths and DOS drive mappings
  without opening other shares. It does not discover SMB servers or shares.
- The probe does not modify fixture files, shares, mappings, or device state.
  Only the operator changes the fixture. Do not use a drive with other active
  users or programs, and do not force an eject. Keep the test drive letter
  unused between removal and reconnection. The Windows drive type must be
  `DRIVE_REMOVABLE` with a USB, SD, or MMC storage bus; fixed USB drives, SUBST,
  VHDs, and devices whose storage properties cannot be verified do not qualify.

## Run

```powershell
$run = '.\tests\xui\run_file_dialog_win32_real_volume_test.ps1'
& $run -SdkDir .\build -BuildOnly
& $run -SdkDir .\build -Mode SmbChange -IsolatedAccount `
    -FixtureRoot '\\test-server\disposable\xui-file-dialog-acceptance'
# Alternatively, use the existing mapping to that share:
& $run -SdkDir .\build -Mode SmbChange -IsolatedAccount `
    -FixtureRoot 'S:\xui-file-dialog-acceptance'
& $run -SdkDir .\build -Mode RemovableCycle -IsolatedAccount `
    -FixtureRoot 'R:\xui-file-dialog-acceptance'
```

Run only the commands for fixtures that actually exist. Reset `after.txt` to
`before.txt` manually between runs. For SMB, wait for the prompt, rename the
marker on the managed fixture and press Enter. For removable media, first
safely remove the designated device and press Enter. At the next prompt,
reconnect the same device at the same letter, rename `child\before.txt` to
`child\after.txt`, then press Enter. The probe checks for drive/media loss
before exercising the error, and verifies the volume serial after reconnect.

Both modes verify the exact listing and down/up navigation, then refresh after
independent Win32 checks confirm the changed fixture. The SMB mode retries
the initial and changed marker listings up to 12 times at one-second intervals
for client caching, including a reset between runs. The dialog must retain
its path and pending result, replace the old row, clear its selection, and
commit only the newly selected path through one result callback.

The removable mode requires `XUI_ERROR_FILE_NOT_FOUND` while absent. A
generic backend failure can originate from Places before the directory is
checked, so it is not sufficient. The open dialog's path, listing, selection,
focus, filter, and pending result must survive. For a drive-letter fixture the
probe checks the Places entry against the Windows logical drive mask on open
and after each refresh. An empty reader can retain its drive letter. This is
a change between operations, not a timing or re-entry test during enumeration.

| Exit | Meaning |
| --- | --- |
| `0` | `PASS` for the requested live scenario, or compilation only with `-BuildOnly`. |
| `1` | Build or test setup error. |
| `2` | FileDialog assertion failed after the relevant prerequisites were observed. |
| `77` | `SKIP`: no eligible fixture, unsafe session, or operator/media transition not observed. |
| `124` | 180-second test deadline expired (includes operator time and blocked I/O). |

Build-only and `SKIP` are not acceptance. Record the SDK hash, path type and
`PASS` output from a live remote SMB run and from a physical removable cycle.
Run both UNC and mapped forms with a reset fixture if both path forms need sign-off.
