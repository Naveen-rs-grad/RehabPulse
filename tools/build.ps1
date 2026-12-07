param(
    [string]$OutputDirectory = (Join-Path $env:TEMP 'RehabPulse-firmware-build'),
    [string]$ArduinoCli = '',
    [string]$ArmGcc = '',
    [ValidateSet('All','ESP32','STM32','Tests')][string]$Target = 'All'
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$OutputDirectory = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
function Invoke-Checked {
    param([string]$Tool,[string[]]$Arguments)
    & $Tool @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Tool exited with $LASTEXITCODE" }
}
if ($Target -in @('All','Tests')) {
    $testDir = Join-Path $OutputDirectory 'tests'
    New-Item -ItemType Directory -Path $testDir -Force | Out-Null
    Invoke-Checked 'gcc' @('-std=c11','-Wall','-Wextra','-Werror',"-I$repo/MasterPrcoessor/Inc",
        '-c',"$repo/MasterPrcoessor/Src/rehab_central.c",'-o',"$testDir/central.o")
    Invoke-Checked 'gcc' @('-std=c11','-Wall','-Wextra','-Werror',"-I$repo/MasterPrcoessor/Inc",
        '-c',"$repo/MasterPrcoessor/Src/rehab_profiles.c",'-o',"$testDir/profiles.o")
    Invoke-Checked 'g++' @('-std=c++17','-Wall','-Wextra','-Werror',
        "-I$repo/libraries/RehabPulse/src","-I$repo/MasterPrcoessor/Inc",
        "$repo/tests/test_telemetry.cpp","$testDir/central.o","$testDir/profiles.o",'-o',"$testDir/test_telemetry.exe")
    Invoke-Checked "$testDir/test_telemetry.exe" @()
    Invoke-Checked 'g++' @('-std=c++17','-Wall','-Wextra','-Werror',
        "-I$repo/MasterPrcoessor/Inc","$repo/tests/test_profiles.cpp",
        "$testDir/central.o","$testDir/profiles.o",'-o',"$testDir/test_profiles.exe")
    Invoke-Checked "$testDir/test_profiles.exe" @()
}
if ($Target -in @('All','ESP32')) {
    if (!$ArduinoCli) {
        $candidate = Get-Command arduino-cli -ErrorAction SilentlyContinue
        if ($candidate) { $ArduinoCli=$candidate.Source }
        else { $ArduinoCli=Join-Path $env:LOCALAPPDATA 'Programs/Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe' }
    }
    $cliConfig = Join-Path $env:USERPROFILE '.arduinoIDE/arduino-cli.yaml'
    $cliArgs = @()
    if (Test-Path -LiteralPath $cliConfig) { $cliArgs=@('--config-file',$cliConfig) }
    $scratch = Join-Path $OutputDirectory 'scratch'
    New-Item -ItemType Directory -Path $scratch -Force | Out-Null
    $previousTemp=$env:TEMP; $previousTmp=$env:TMP; $previousCache=$env:ARDUINO_BUILD_CACHE_PATH
    try {
        $env:TEMP=$scratch; $env:TMP=$scratch
        $env:ARDUINO_BUILD_CACHE_PATH=Join-Path $OutputDirectory 'arduino-cache'
        foreach ($sketch in @('esp32_loadcell','esp32_receiver','imu_sensor')) {
            Invoke-Checked $ArduinoCli ($cliArgs + @('compile','--fqbn','esp32:esp32:esp32',
                '--library',"$repo/libraries/RehabPulse",'--warnings','all',
                '--build-path',"$OutputDirectory/$sketch","$repo/ESP32/$sketch"))
        }
    } finally {
        $env:TEMP=$previousTemp; $env:TMP=$previousTmp; $env:ARDUINO_BUILD_CACHE_PATH=$previousCache
    }
}
if ($Target -in @('All','STM32')) {
    if (!$ArmGcc) {
        $candidate=Get-Command arm-none-eabi-gcc -ErrorAction SilentlyContinue
        if ($candidate) { $ArmGcc=$candidate.Source }
        else {
            $candidate=Get-ChildItem 'C:/ST/STM32CubeIDE_*/STM32CubeIDE/plugins/com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.*/tools/bin/arm-none-eabi-gcc.exe' -ErrorAction SilentlyContinue | Select-Object -First 1
            if (!$candidate) { throw 'Pass -ArmGcc with the path to arm-none-eabi-gcc.exe.' }
            $ArmGcc=$candidate.FullName
        }
    }
    $armBin=Split-Path -Parent $ArmGcc
    $stm="$repo/MasterPrcoessor"
    $dest="$OutputDirectory/stm32"
    New-Item -ItemType Directory -Path $dest -Force | Out-Null
    $flags=@('-mcpu=cortex-m4','-mthumb','-mfpu=fpv4-sp-d16','-mfloat-abi=hard',
        '-std=c11','-Os','-g3','-ffunction-sections','-fdata-sections','-Wall','-Wextra',
        '-DSTM32F411xE','-DUSE_HAL_DRIVER',"-I$stm/Inc",
        "-I$stm/Drivers/STM32F4xx_HAL_Driver/Inc","-I$stm/Drivers/CMSIS/Include",
        "-I$stm/Drivers/CMSIS/Device/ST/STM32F4xx/Include")
    $sources=@("$stm/Src/main.c","$stm/Src/rehab_app.c","$stm/Src/rehab_central.c","$stm/Src/rehab_profiles.c",
        "$stm/Src/stm32f4xx_it.c","$stm/Src/stm32f4xx_hal_msp.c","$stm/Src/system_stm32f4xx.c",
        "$stm/GCC/syscalls.c")
    foreach ($module in @('uart','rcc','rcc_ex','flash','flash_ex','flash_ramfunc',
        'gpio','dma_ex','dma','pwr','pwr_ex','cortex','exti')) {
        $sources+="$stm/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal_$module.c"
    }
    $sources+="$stm/Drivers/STM32F4xx_HAL_Driver/Src/stm32f4xx_hal.c"
    $objects=@()
    foreach ($source in $sources) {
        $object="$dest/$([IO.Path]::GetFileNameWithoutExtension($source)).o"
        Invoke-Checked $ArmGcc ($flags+@('-c',$source,'-o',$object))
        $objects+=$object
    }
    $startup="$stm/Startup/startup_stm32f411retx.s"
    $startupObject="$dest/startup.o"
    Invoke-Checked $ArmGcc ($flags+@('-x','assembler-with-cpp','-c',$startup,'-o',$startupObject))
    $objects+=$startupObject
    $elf="$dest/RehabPulse.elf"
    Invoke-Checked $ArmGcc ($flags+$objects+@('-nostartfiles','--specs=nano.specs','--specs=nosys.specs',
        "-T$stm/GCC/STM32F411RE.ld",'-Wl,--gc-sections',"-Wl,-Map=$dest/RehabPulse.map",
        '-Wl,--print-memory-usage','-u','_printf_float','-lm','-o',$elf))
    Invoke-Checked "$armBin/arm-none-eabi-objcopy.exe" @('-O','ihex',$elf,"$dest/RehabPulse.hex")
    Invoke-Checked "$armBin/arm-none-eabi-objcopy.exe" @('-O','binary',$elf,"$dest/RehabPulse.bin")
    Invoke-Checked "$armBin/arm-none-eabi-size.exe" @($elf)
}
Write-Output "Artifacts: $OutputDirectory"
