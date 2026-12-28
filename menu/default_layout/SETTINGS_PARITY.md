# Settings screen: parity with stock

Scope: every setting the Switch 1 has, drawn and behaving as the Switch 2 Settings applet does.
Sources: `040000000000100e` of the Switch 2 (layouts, `Sequence/*.ainb`, `exefs/main`) and the Switch 1 `qlaunch` strings.

Status: `[x]` works, `[~]` partly (value only, or not stock's look), `[ ]` missing.
"Stock applet" marks a control where stock itself starts a library applet or the software keyboard.

## Screen framework (every page needs it)

- [ ] Row components from the layouts: `LCmnBtnNavL*`, `LCmnLine*`, `LCmnHeader1/2`, `LSetTextInfo*`
- [x] Separators (`Line` part values)
- [ ] Header marks
- [x] Clipping; scroll indicator
- [ ] `LCmnScrollFade`
- [x] Scrolling (stock scroller: lock area, 7/4 frame cursor scroll, drag, fling)
- [x] Dropdown (`CmnPopupMenu` + `CmnPUCheckBtnVS`): placement by the button, no title card
- [ ] Button cursor, press and release animations
- [x] Open and close animation (8 frames)
- [ ] Dialogs (`CmnDlgBase`, already in `dialogs.json`)

## Pages

### Support / Health & Safety
- [ ] Safety precautions (stock applet: offline web)
- [ ] Error history: list and details
- [x] Support URL box with illustration and code
- [ ] Version lines, warranty and activation date

### Airplane Mode
- [x] Airplane Mode switch, with stock's radio logic (untested on console)
- [x] Bluetooth, Wi-Fi, NFC: shown only in airplane mode, fading in
- [x] Notes under each row
- [x] "Connected to a TV" note, switch greyed out (untested on console)
- [x] Dialogs: disconnect Bluetooth controllers, Bluetooth stays on when docked (untested on console)

### Screen Brightness
- [x] Brightness slider, Auto-Brightness (slider step of 5% is a guess; untested on console)
- [x] "Can't be changed while connected to a TV"

### Bluetooth Audio
- [x] Device list with connect, disconnect, remove (not tried on a console)
- [x] Pairing screen and its dialogs (not tried on a console)

### Internet
- [~] Connection status block (not tried on a console)
- [~] Internet Settings: network search, connect with password, saved networks, clear settings, manual setup (not tried on a console)
- [~] Change settings: IP, DNS, proxy, MTU, auto-connect, hidden network (not tried on a console)
- [~] Wired connection: listed only while connected or once saved
- [~] Test connection: internet reachable, names and local IP
- [ ] Test connection: global IP, NAT type, download and upload speed
- [~] Networks that need user registration: the system's web sign-in applet (not tried on a console)
- [ ] Enterprise networks (the console does not support WEP)

### Parental Controls
- [ ] First setup (app or console), PIN entry
- [ ] Restriction level, per-item restrictions, unlink, delete

### Accessibility
- [ ] Change display colors, Zoom, Button mapping (and Quick Settings toggle)

### Data Management
- [ ] Storage meters
- [ ] Manage software (list, detail, move, delete, verify)
- [ ] Delete save data; transfer save data; Save Data Cloud
- [ ] Screenshots and videos (manage, copy)
- [ ] Move data between memory and card; quick delete (archive)

### Users
- [x] Add user (stock applet)
- [ ] User list with each user's page (profile, nickname, icon, link account, delete)
- [~] Skip user selection
- [ ] Reorder

### Controllers & Accessories
- [~] Change grip/order (stock applet), vibration
- [ ] Disconnect controllers, update controllers
- [ ] Calibrate sticks, calibrate motion controls
- [ ] Test input devices (buttons, sticks, touch)
- [ ] Swap A/B, Pro Controller wired communication, USB keyboard language, mouse

### Audio
- [ ] Output and input selection, TV sound, mute when headphones disconnect
- [ ] Lower max headphone volume, test output, test microphone

### TV Settings (Display)
- [~] Resolution, RGB range, match TV power, burn-in reduction
- [ ] Adjust screen size, video output information

### Mii
- [x] Page layout with logo
- [~] Mii list (stock applet: miiEdit)
- [ ] Create, send/receive, QR code entry points

### amiibo
- [ ] Owner and nickname, delete game data, reset

### Themes
- [~] Basic Light / Basic Dark

### Notifications
- [~] Download and sound switches
- [ ] Friend, Nintendo Switch Online and alarm pages

### Sleep Mode
- [~] Auto-sleep times, media, AC adapter
- [ ] Wired connection in sleep, wake-up sound in TV mode

### System
- [x] Page order, spacing and notes as stock
- [ ] System update, dock update
- [~] Nickname; language and region (read only today)
- [~] Date and time, time zone picker, internet sync over NTP (not tried on a console)
- [ ] Language and region pickers
- [~] Battery % (home shows it), screen lock, auto-update, error sharing
- [~] Serial information, licence, intellectual property, e-label (not tried on a console)
- [ ] Data-clear options, system transfer

## Left out (Switch 2 only)

HDR, VRR, 120 Hz, ALLM, microphone settings, virtual surround, GameChat speech settings, Joy-Con 2 mouse,
camera, GL/GR buttons, text size and other Switch 2 accessibility items, "Stop charging around 80-90%",
Nintendo Switch software handling.
