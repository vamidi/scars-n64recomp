# Kyujo RSP interpreter (optional backend)

`rsp_cpu.c` is from Kyujo (`D:\Personal\C++\Kyujo`, GPL-3.0). It is included
here only for the optional `SCARS_KYUJO_RSP=ON` backend, which runs the ROM's
real `aspMain` with a true 4 KiB IMEM/DMEM and 12-bit PC.

**Licensing:** enabling this backend and distributing the resulting binary
means the distribution is covered by GPL-3.0. The default build does not include
it (`SCARS_KYUJO_RSP=OFF`).

The backend is selected at runtime with `SCARS_RSP_INTERPRETER=1` (and
`SCARS_AUDIO_HLE=0`). It is slower than the HLE but produces the hardware's
MIXER/ENVMIXER/POLEF output by construction.
