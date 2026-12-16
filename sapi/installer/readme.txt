Infovox 230 Reborn: SAPI 5 voices for Windows

1. What this is

Infovox 230 Reborn is the Infovox 230 speech synthesizer of the 1990s, rebuilt
from the original program so that it sounds exactly the same.
This package adds it to Windows as SAPI 5 voices. Screen readers and other
programs that use Windows voices can then speak with it.

There are 60 voices: 12 languages with 5 speakers each.
The languages are American English, British English, Danish, Dutch, Finnish,
French, German, Icelandic, Italian, Norwegian, Castilian Spanish and Swedish.
The speakers are Male, Female, Giant, Child and Zombie.

It works with 32-bit and 64-bit programs, on Windows XP (Service Pack 2) up to
Windows 11. The 32-bit engine needs a processor with SSE2 (any PC made after
about 2003 has it).

2. Using a voice

In NVDA: open the NVDA menu, Preferences, Settings, Speech. Press the Change
button next to Synthesizer and choose Microsoft Speech API version 5. Then
choose a voice whose name starts with Infovox 230 Reborn.
There is also an NVDA add-on for this synthesizer on the same download page.
It answers a little faster than SAPI 5 and has its own settings in NVDA.

In other programs: choose the voice where the program lists its voices.

3. The voice manager

Open it from the Start menu: Infovox 230 Reborn, then Infovox 230 Reborn
Voice Manager. Every control has a label and an access key.

The list shows all voices. Each line says whether the voice is in the voice
list of Windows, which is where other programs find it.

Test speaks the text in the box below the list. Stop ends it.
New voice makes your own voice, starting from the selected one.
Edit changes one of your own voices. Delete removes one of them.
Add to voice list and Remove from voice list change what other programs see.
Windows asks for the permission of an administrator for these two.
Export writes a voice to a file. Import reads such a file as a new voice.
Settings holds what is the same for every voice.
Help explains the buttons. In the dialogs, Help explains every field.

4. The values of a voice

Language: the language the voice speaks.
Speaker: Male, Female, Giant, Child or Zombie.
Pitch, 0 to 100: how high the voice is.
Intonation, 0 to 100: how much the pitch moves. 0 is flat.
Aspiration, 0 to 100: how breathy the voice is. 90 and above is a whisper.
Speed, 20 to 600 percent: 100 is the normal speed.
Volume, 0 to 100.
Language rules version: 2.2 (the newer rules) or 1.12.

A change to one of your voices is heard the next time a program speaks.
The program does not have to be started again.

5. Settings

Pause after speech: the silence kept after the last word. A small value
makes a screen reader answer faster. The engine's own pause is about one
second; 60 milliseconds is kept unless you change it.
Longest pause inside speech: the engine pauses about 900 milliseconds
between sentences. Longer pauses than this value are cut to it. 400 is the
value at the start. 0 leaves every pause as the engine makes it.
Remove the silence before speech: on makes the voice start at once.
Text mode: whole sentences, word by word, or spell every character.
Use the pronunciation dictionaries: on or off.

The settings are for your user account. They work at once.

6. Pronunciation dictionaries

The voice manager has two buttons that open a dictionary in Notepad: one
dictionary for all languages, and one for the language of the selected voice.
Each line is one entry: the word, an equals sign, and what to say instead.
  hello = hullo
An exclamation mark in front means: only with exactly these capitals.
A question mark in front means: only if the engine does not know the word.
Lines that start with # are notes.
Save the file. The voice uses it the next time it speaks.

7. What programs can ask of the voice

Rate, pitch and volume changes, silences, spelling, bookmarks, word and
sentence positions, stopping at once, and skipping sentences forward or back.

8. Removing it

Use Apps or Add or Remove Programs in Windows and choose Infovox 230 Reborn.
All of its voices leave the voice list. Your own voices stay stored in your
user account, in case you install it again. To remove them too, delete them
in the voice manager before you uninstall.

9. Windows XP and Vista

Use the installer whose name ends in setup-xp.exe. It installs the same
files. The other installer needs Windows 7 or later.

10. License and source

The SAPI 5 engine and the voice manager are free software under the GNU
General Public License, version 3 or later. See License.txt.
Source code: https://github.com/joshknnd1982/infovox-230-reborn
