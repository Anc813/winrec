@echo off
setlocal enabledelayedexpansion

echo ===================================================
echo               Winrec Multitrack Mixer
echo ===================================================
echo.

if not exist multitrack (
    echo Error: "multitrack" folder not found.
    pause
    exit /b 1
)

echo Last 15 files in "multitrack" folder:
echo ---------------------------------------------------
set "idx=0"
for /f "delims=" %%f in ('dir /b /o:-d multitrack\*.m4a 2^>nul') do (
    set /a idx+=1
    if !idx! LEQ 15 (
        set "file[!idx!]=%%f"
        echo !idx!] %%f
    )
)

if !idx! EQU 0 (
    echo No .m4a files found in "multitrack" folder.
    pause
    exit /b 1
)
echo ---------------------------------------------------
echo.

set /p choices="Select file number(s) to mix (comma-separated, e.g. 1 or 1,2,3 or press Enter for ALL): "

if "%choices%"=="" (
    set "selected_indices="
    for /l %%i in (1,1,!idx!) do (
        set "selected_indices=!selected_indices! %%i"
    )
) else (
    set "selected_indices="
    for %%i in (%choices%) do (
        set "selected_indices=!selected_indices! %%i"
    )
)

set "inputs="
set "inputs_count=0"
set "first_file_name="
set "last_file_name="
for %%i in (!selected_indices!) do (
    set "f=!file[%%i]!"
    if not "!f!"=="" (
        if "!first_file_name!"=="" set "first_file_name=!f!"
        set "inputs=!inputs! -i "multitrack\!f!""
        set "last_file_name=!f!"
        set /a inputs_count+=1
    )
)

if !inputs_count! EQU 0 (
    echo Error: Invalid selection.
    pause
    exit /b 1
)

if not exist mixed (
    mkdir mixed
)

echo.
if !inputs_count! EQU 1 goto :single_file
goto :multiple_files


:single_file
set "single_file=multitrack\!last_file_name!"
echo Processing single file: !single_file!
echo Detecting audio streams inside the file...

set "temp_file=temp_streams_%RANDOM%.txt"
ffprobe -v error -select_streams a -show_entries stream=index -of csv=p=0 "!single_file!" > "!temp_file!" 2>nul

set "stream_count=0"
if exist "!temp_file!" (
    for /f "usebackq delims=" %%c in ("!temp_file!") do (
        set /a stream_count+=1
    )
    del "!temp_file!" 2>nul
)

if !stream_count! LEQ 1 (
    echo File only has !stream_count! audio stream(s). No mixing needed.
    goto :end
)

echo Found !stream_count! audio streams. Mixing...
set "filter="
set /a max_stream_idx=!stream_count! - 1
for /l %%s in (0,1,!max_stream_idx!) do (
    set "filter=!filter![0:a:%%s]"
)
set "filter=!filter!amix=inputs=!stream_count!:duration=longest"

echo Running ffmpeg...
ffmpeg -y -i "!single_file!" -filter_complex "!filter!" -c:a aac -b:a 192k "mixed\mixed_!last_file_name!"
if !errorlevel! EQU 0 (
    echo.
    echo Success! Mixed file saved to: mixed\mixed_!last_file_name!
) else (
    echo.
    echo Error: ffmpeg failed.
)
goto :end


:multiple_files
echo Processing !inputs_count! separate files...
set "filter="
set /a max_input_idx=!inputs_count! - 1
for /l %%s in (0,1,!max_input_idx!) do (
    set "filter=!filter![%%s:a]"
)
set "filter=!filter!amix=inputs=!inputs_count!:duration=longest"

set "out_name=!first_file_name:~0,-4!_mixed_combined.m4a"
echo Running ffmpeg...
ffmpeg -y !inputs! -filter_complex "!filter!" -c:a aac -b:a 192k "mixed\!out_name!"
if !errorlevel! EQU 0 (
    echo.
    echo Success! Mixed combined file saved to: mixed\!out_name!
) else (
    echo.
    echo Error: ffmpeg failed.
)
goto :end


:end
echo.
pause
