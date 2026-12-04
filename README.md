# Finals

StudentVUE grades for Omarchy: what you need on the final, what-if scores, and a notification and email when grades change.

`bin/build` builds, `bin/test` tests, `bin/install` installs for your user and turns on a check every 30 minutes
(`systemctl --user disable --now finals.timer` turns it off).

It signs in as the StudentVUE app does: the JSON API first, the older SOAP one where the district has no JSON, and the website where the
district lets only the newest official app in. Passwords are
in the keyring; grades are in `~/.local/share/finals`, other profiles in its `profiles` folder. A rejected password stops that profile's checks so the account is not locked.

| Key | Action |
| --- | --- |
| Up / Down | Previous or next class |
| O | Home |
| C | Compare |
| 1 / 2 / 3 | Final, What if, History |
| R | Check grades now |
| S | Settings |
| P | Next profile |
| ? | Shortcuts |
| Q | Quit |

## Waybar

`finals bar` prints Waybar's JSON module format. Add `"custom/finals"` to a modules list and:

```jsonc
"custom/finals": {
  "exec": "~/.local/bin/finals bar",
  "return-type": "json",
  "interval": 5,
  "on-click": "omarchy-launch-or-focus finals ~/.local/bin/finals"
}
```

## Windows PC

`bin/deploy-windows` builds and installs on the PC over SSH; `bin/to-pc` hands it every profile's sign-in and alert settings.
