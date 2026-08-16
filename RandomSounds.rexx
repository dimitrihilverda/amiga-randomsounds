/* RandomSounds.rexx - the no-compiler version.

   Plays a random sound from a folder after a random delay, works through
   every file once before reshuffling, and runs hidden if you start it with:

       Run >NIL: <NIL: rx SYS:Tools/RandomSounds.rexx

   There is no hotkey in this version - stop it with Status / Break, or use
   the C commodity (RandomSounds.c) if you want a hotkey.

   Needs: rexxsupport.library (in LIBS:, standard on OS 2.0+)
          a player command that takes a filename, e.g. Play16 from Aminet.
*/

/* ---- settings ------------------------------------------------------ */

SoundDir = 'SYS:Tools/Sounds'      /* folder with the sound files        */
Player   = 'Play16'                /* command that plays one file        */
MinDelay = 60                      /* shortest gap, seconds              */
MaxDelay = 300                     /* longest gap, seconds               */
Pattern  = '#?'                    /* AmigaDOS pattern to match          */
TmpFile  = 'T:RandomSounds.tmp'

/* -------------------------------------------------------------------- */

if ~show('L','rexxsupport.library') then
    call addlib('rexxsupport.library', 0, -30, 0)

call random(1, 1000, time('S') + time('R') * 1000)

last = ''

do forever

    /* --- rebuild the list, so files added while running are picked up - */

    address command 'List >'TmpFile '"'SoundDir'"' 'PAT "'Pattern'" FILES LFORMAT="%N"'

    n = 0
    if open('fh', TmpFile, 'R') then do
        do while ~eof('fh')
            line = strip(readln('fh'))
            if line \= '' then do
                n = n + 1
                file.n = line
            end
        end
        call close 'fh'
    end
    address command 'Delete >NIL: 'TmpFile 'QUIET'

    if n = 0 then do
        address command 'Wait' MaxDelay 'SECS'
        iterate
    end

    /* --- shuffle (Fisher-Yates) --------------------------------------- */

    do i = n to 2 by -1
        j = random(1, i)
        t = file.i; file.i = file.j; file.j = t
    end

    /* don't repeat the last file of the previous round straight away */
    if n > 1 & file.1 = last then do
        j = random(2, n)
        t = file.1; file.1 = file.j; file.j = t
    end

    /* --- play the whole bag ------------------------------------------- */

    do i = 1 to n
        secs = random(MinDelay, MaxDelay)
        address command 'Wait' secs 'SECS'

        path = SoundDir
        if right(path, 1) \= ':' & right(path, 1) \= '/' then path = path'/'
        path = path || file.i

        address command Player '"'path'"'
        last = file.i
    end

end

exit 0
