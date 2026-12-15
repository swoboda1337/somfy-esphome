ESPHome Somfy remote component based off of https://github.com/Legion2/Somfy_Remote_Lib/

Commands are: MY, UP, MYUP, DOWN, MYDOWN, UPDOWN, MYUPDOWN, PROG, SUNFLAG, FLAG, STEPDOWN, TOGGLE, SENSOR. Address should be a random 24 bit (or 6 hex digit) number. Can create any number of remotes, buttons or covers.

The RF board needs to use 433.42 MHz not 433.92 MHz. The [CC1101](https://esphome.io/components/cc1101/) and [SX127x](https://esphome.io/components/sx127x/) components built into ESPHome both work, see their docs for wiring and the other options.

Example yaml for CC1101 (update pins for your board):

    spi:
      clk_pin: GPIO18
      miso_pin: GPIO19
      mosi_pin: GPIO23

    cc1101:
      cs_pin: GPIO5
      frequency: 433.42MHz

    remote_receiver:
      pin: GPIO12
      filter: 200us
      idle: 6000us

    remote_transmitter:
      pin: GPIO13
      carrier_duty_percent: 100%
      on_transmit:
        then:
          - cc1101.begin_tx
      on_complete:
        then:
          - cc1101.begin_rx

Example yaml for SX127x (update pins for your board):

    spi:
      clk_pin: GPIO5
      mosi_pin: GPIO27
      miso_pin: GPIO19

    sx127x:
      cs_pin: GPIO18
      rst_pin: GPIO23
      bandwidth: 50_0kHz
      frequency: 433.42MHz
      modulation: OOK
      bitsync: false
      packet_mode: false
      rx_start: true
      rx_floor: -90
      pa_pin: BOOST
      pa_power: 17

    remote_receiver:
      pin:
        number: GPIO32
        mode:
          input: true
          output: true
          pullup: true
          open_drain: true
        allow_other_uses: true
      filter: 200us
      idle: 6000us

    remote_transmitter:
      pin:
        number: GPIO32
        mode:
          input: true
          output: true
          pullup: true
          open_drain: true
        allow_other_uses: true
      eot_level: false
      carrier_duty_percent: 100%
      on_transmit:
        then:
          - sx127x.set_mode_standby
          - remote_transmitter.digital_write: false
          - sx127x.set_mode_tx
      on_complete:
        then:
          - sx127x.set_mode_standby
          - remote_transmitter.digital_write: true
          - sx127x.set_mode_rx

Every `somfy:` entry decodes every frame on the band, not just its own address. Use `on_command` to react to frames from other remotes, for example to keep a cover in sync when a physical remote is used. The trigger gets `address` (24 bit), `command` (the 4 bit command, see the enum above) and `code` (the 16 bit rolling code). A single button press sends the same frame two or three times with the same rolling code, so compare `code` to the last one seen if you only want to act once per press:

    globals:
      - id: last_code
        type: uint16_t
        initial_value: '0'

    somfy:
      - address: 0x111111
        id: remote_1
        on_command:
          - if:
              condition:
                lambda: 'return address == 0xAABBCC && code != id(last_code);'
              then:
                - lambda: 'id(last_code) = code;'
                - if:
                    condition:
                      lambda: 'return command == 0x2;'
                    then:
                      - cover.template.publish:
                          id: my_cover
                          state: OPEN
                - if:
                    condition:
                      lambda: 'return command == 0x4;'
                    then:
                      - cover.template.publish:
                          id: my_cover
                          state: CLOSED
                - if:
                    condition:
                      lambda: 'return command == 0x1;'
                    then:
                      - cover.template.publish:
                          id: my_cover
                          current_operation: IDLE

This only updates the reported state. Calling `cover.open`, `cover.close` or `cover.stop` instead would run the cover's actions and transmit the command again on this remote's address. If the cover has no publish action (for example `time_based`), guard its actions with a global that the trigger sets while it is syncing.

Example yaml for Somfy:

    external_components:
    - source:
        type: git
        url: https://github.com/swoboda1337/somfy-esphome
        ref: main
      refresh: 5min

    somfy:
      - address: 0x111111
        id: remote_1

    binary_sensor:
      - platform: somfy
        address: 0x222222
        sunny:
          name: "Sunny"
        windy:
          name: "Windy"

    button:
      - platform: template
        name: "Somfy PROG"
        on_press:
          then:
            - somfy.send_command:
                id: remote_1
                command: PROG
                repeat: 1

    cover:
      - platform: template
        name: "Somfy Cover"
        open_action:
          - somfy.send_command:
              id: remote_1
              command: DOWN
              repeat: 1
        close_action:
          - somfy.send_command:
              id: remote_1
              command: UP
              repeat: 1
        optimistic: true

## Rolling code

Each `somfy:` entry keeps its rolling code in the ESPHome preferences. Two optional settings:

- `initial_code`: the code to start at when nothing is stored yet (first boot, or after moving remotes from
  another device). Without it the code starts at 0. Once a code is stored, this setting is ignored; use the
  `somfy.set_code` action to change it later.
- `save_immediately` (default `false`): write the code to flash after every command instead of at the next
  `flash_write_interval` (default 1 min). Without it, a power cut within that minute makes the next commands reuse
  codes the motor has already seen, and the motor ignores them until the code has passed them again. The cost is
  one flash write per command.

On an ESP8266, ESPHome keeps preferences in RTC memory unless `restore_from_flash: true` is set under `esp8266:`.
RTC memory survives a reboot but not a power cut, so set it there.

```yaml
somfy:
  - address: 0x111111
    id: remote_1
    initial_code: 1200
    save_immediately: true
```

The current code can be read in a lambda with `id(remote_1).get_code()`, for example to show it in Home Assistant
as a backup. A text sensor shows it as a plain number: Home Assistant ignores `accuracy_decimals` on a numeric
sensor without a unit or state class and shows "1200.0", and a state class would add long-term statistics.
A long `update_interval` with a `component.update` after each command keeps it current without polling:

```yaml
text_sensor:
  - platform: template
    name: "Somfy remote 1 code"
    id: remote_1_code
    lambda: 'return to_string(id(remote_1).get_code());'
    update_interval: 1h

cover:
  - platform: template
    name: "Somfy cover 1"
    optimistic: true
    open_action:
      - somfy.send_command: {id: remote_1, command: UP}
      - component.update: remote_1_code
```
