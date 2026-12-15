# hermes-net

Network subsystems of the HERMES telecommunication system: https://rhizomatica.org/hermes .


# Compile And Install

To compile and install what every HERMES station needs (uucpd, uuxcomp, the
helper scripts, the uucpd service and the modem's ALSA loopback routing),
whichever radio controller drives the radio, run:

* make
* make install

On an sBitx, also install the name of its i2c bus, which either controller
uses:

* make install_sbitx_hw

The radio controller is separate. hermes-radio-daemon has its own
repository. For the old sBitx controller (sbitx_controller, sbitx_client,
sbitx.service and /etc/sbitx), which cannot run alongside it, run:

* make trx_v2-userland
* make install_sbitx_controller

(`make v2` and `make install_v2` do all of the sBitx steps at once, as
before.)

If installing a station with Mercury, run:

* make install_mercury

Additionally, if installing in a gateway station, run:

* make install_gateway

Units go to /usr/lib/systemd/system and none is enabled. Change a station's
uucpd options in /etc/default/uucpd, and anything else with a drop-in in
/etc/systemd/system/<unit>.d/.

The Debian packaging builds two packages: uucpd, which has what every
station needs, and sbitx-controller.

For building the HERMES version 1 (uBitx-based), run:

* make v1

To install v1, run:

* make install_v1

To compile the firmware for v1 radio, run:

* make trx_v1-firmware

To upload the firmware to the Arduino Nano based transceiver (v1), run:

* make ispload


# Sub-projects

The repository contains all sub-projects which compose the hermes network stack.
Each entry in the list bellow contains a brief explanation of each directory
in this repository.

## uuxcomp

Uuxcomp is a uucp uux wrapper to be used with postfix email transport. It
compresses the email payload with xz and carries transcoding of specific formats, while
also providing an rmail wrapper to decompress the content at destination host.

## trx_v1-firmware

Rhizomatica's v1 µbitx-based radio transceiver Arduino Nano firmware.

## trx_v1-userland

Rhizomatica's v1 µbitx-based radio transceiver control utils. 

## trx_v2-firmware

Rhizomatica's v2 sbitx-based radio transceiver ATtiny85 firmware (experimental).

## trx_v2-userland

Rhizomatica's v2 sbitx-based radio transceiver control utils.

## uucpd

UUCPD is composed by a control daemon, uucpd, which transports uucp payload
between uucico and the HF modem. It also contains uuport, a tool to be used in a uucico
port in pipe mode to connect uucico to the uucpd daemon.

uucpd works with a stock Taylor UUCP. For the **fast track** (uucpd's `-F`, the
pre-agreed startup that cuts the UUCP handshake from six HF line turnarounds to two),
and for uucpd's status messages (`-m`), use Rhizomatica's modified UUCP:
https://github.com/Rhizomatica/uucp (Debian packages for amd64 and arm64 at
https://debian.hermes.radio). How to enable it, and in what order across a network, is in
[uucpd/README.md](uucpd/README.md#pre-agreed-startup--f).

## system_scripts

Core scripts which performance many different tasks in network orchestration,
like email management and media transcoding.


## system_services

System service files, like init files and udev rules.


## include

Contains header common to more than one project.


### Authors

Most of the code was written by Rafael Diniz <rafael@rhizomatica.org> with
contributions by Carlos Paulino <chgp@riseup.net>.

