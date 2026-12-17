#!/bin/sh
printf Shere
read -r line || exit 1
[ "$line" = finish ] || exit 1
printf OOOOOO
