_fd_ram_start = ORIGIN(RAM);
_fd_ram_end = ORIGIN(RAM) + LENGTH(RAM);

SECTIONS
{
  .fd_noinit (NOLOAD) : ALIGN(8)
  {
    . = ALIGN(8);
    _fd_noinit_start = .;
    KEEP(*(.noinit))
    KEEP(*(.noinit.*))
    . = ALIGN(8);
    _fd_noinit_end = .;
  } >RAM
}
