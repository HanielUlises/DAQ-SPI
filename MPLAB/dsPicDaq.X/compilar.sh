#!/bin/bash
# Compila dsPicDaq con XC-DSC sin MPLAB X (Linux) y deja el .hex en
# MPLAB/dsPicDaq.hex. Usa las mismas opciones que el proyecto de MPLAB X
# (-O1, pila de 16 bytes con guarda).
#
#   ./compilar.sh          fase 1: DAC + encoder, trama de 8 bytes
#                          -> MPLAB/dsPicDaq.hex
#   ./compilar.sh fase2    fase 2: además lee el ADS8343 (CS en RB7) y lo
#                          envía en una trama de 16 bytes (-DDAQ_FASE2)
#                          -> MPLAB/dsPicDaqFase2.hex
#
# Variables de entorno:
#   XC   carpeta bin de XC-DSC  (por omisión /opt/microchip/xc-dsc/v4.00/bin)
#   DFP  carpeta xc16 del pack dsPIC33CK-MC_DFP
#        (por omisión ~/.mchp_packs/Microchip/dsPIC33CK-MC_DFP/1.9.370/xc16)
set -euo pipefail

XC=${XC:-/opt/microchip/xc-dsc/v4.00/bin}
DFP=${DFP:-$HOME/.mchp_packs/Microchip/dsPIC33CK-MC_DFP/1.9.370/xc16}
DIR=$(cd "$(dirname "$0")" && pwd)

NOMBRE=dsPicDaq
DEFS=()
EXTRA=()
case ${1:-} in
    "") ;;
    fase2) NOMBRE=dsPicDaqFase2; DEFS=(-DDAQ_FASE2); EXTRA=(adc.c) ;;
    *) echo "Uso: $0 [fase2]" >&2; exit 2 ;;
esac

OUT=$DIR/build/linux/$NOMBRE
HEX=$DIR/../$NOMBRE.hex

cd "$DIR"
rm -rf "$OUT"
mkdir -p "$OUT"

COMUN=(-mcpu=33CK64MC105 "-mdfp=$DFP" -omf=elf)
FUENTES=(main.c enlace.c dac.c reloj.c reinicio.c "${EXTRA[@]}"
         mcc_generated_files/*/src/*.c mcc_generated_files/*/src/*.s)

OBJS=()
for f in "${FUENTES[@]}"; do
    o=$OUT/$(echo "$f" | tr / _).o
    case $f in
        *.c) "$XC/xc-dsc-gcc" "${COMUN[@]}" -c -O1 -msmart-io=1 -Wall -msfr-warn=off "${DEFS[@]}" "$f" -o "$o" ;;
        *.s) "$XC/xc-dsc-gcc" "${COMUN[@]}" -c "$f" -o "$o" ;;
    esac
    OBJS+=("$o")
done

"$XC/xc-dsc-gcc" "${COMUN[@]}" -o "$OUT/$NOMBRE.elf" "${OBJS[@]}" \
    "-Wl,--script=$DFP/support/dsPIC33C/gld/p33CK64MC105.gld,--local-stack,--stack=16,--check-sections,--data-init,--pack-data,--handles,--isr,--no-gc-sections,--fill-upper=0,--stackguard=16,--no-force-link,--smart-io,-Map=$OUT/$NOMBRE.map,--report-mem" \
    | grep -E 'Total "(program|data)"'
"$XC/xc-dsc-bin2hex" "$OUT/$NOMBRE.elf" -a "-mdfp=$DFP"
cp "$OUT/$NOMBRE.hex" "$HEX"
echo "Listo: $(realpath "$HEX")"
