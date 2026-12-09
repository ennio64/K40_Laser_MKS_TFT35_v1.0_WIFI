import os
import sys

Import("env")
platform = env.PioPlatform()
board = env.BoardConfig()

def load_source_files():
  # The project root is src_dir, so PlatformIO would otherwise discover
  # every C/C++ file below K40_Integration (including WiFi/LegacySource).
  # Start from an empty source set and add only the audited manifest entries.
  manifest_path = os.path.join(env['PROJECT_DIR'], 'source-files.txt')
  with open(manifest_path, 'rt') as fp:
    entries = [line.strip().replace('\\', '/') for line in fp
               if line.strip() and not line.lstrip().startswith('#')]

  if not entries:
    raise RuntimeError('source-files.txt is empty; refusing an uncontrolled build')

  missing = [entry for entry in entries
             if not os.path.exists(os.path.join(env['PROJECT_DIR'], entry))]
  if missing:
    raise RuntimeError('Missing source manifest entries: ' + ', '.join(missing))

  base_filter = env.GetProjectOption('build_src_filter')
  if isinstance(base_filter, str):
    base_filter = [base_filter]
  src_filter = ' '.join(base_filter or ['-<*>'])
  src_filter += ' ' + ' '.join(['+<' + entry + '>' for entry in entries])

  proj = env.GetProjectConfig()
  proj.set('env:' + env['PIOENV'], 'build_src_filter', src_filter)
  env.Replace(SRC_FILTER=src_filter)

load_source_files()

env.Append(CPPPATH=[
    os.path.join(env['PROJECT_DIR'], 'Inc'),
    os.path.join(env['PROJECT_DIR'], 'Drivers', 'STM32F4xx_HAL_Driver', 'Inc'),
    os.path.join(env['PROJECT_DIR'], 'Drivers', 'CMSIS', 'Device', 'ST', 'STM32F4xx', 'Include'),
    os.path.join(env['PROJECT_DIR'], 'Drivers', 'CMSIS', 'Include'),
    os.path.join(env['PROJECT_DIR'], 'Middlewares', 'Third_Party', 'FatFs', 'src'),
    os.path.join(env['PROJECT_DIR'], 'Middlewares', 'ST', 'STM32_USB_Host_Library', 'Class', 'MSC', 'Inc'),
    os.path.join(env['PROJECT_DIR'], 'Middlewares', 'Third_Party', 'FatFs', 'src', 'drivers'),
    os.path.join(env['PROJECT_DIR'], 'Drivers', 'STM32F4xx_MKS_Driver', 'Inc'),
    os.path.join(env['PROJECT_DIR'], 'Drivers', 'STM32F4xx_MKS_Driver', 'Src'),
    os.path.join(env['PROJECT_DIR'], 'Drivers', 'libstmf4', 'include'),
    os.path.join(env['PROJECT_DIR'], 'Drivers', 'libstmf4'),
    os.path.join(env['PROJECT_DIR'], 'Middlewares', 'GUI'),
    os.path.join(env['PROJECT_DIR'], 'K40_Integration', 'User'),
    os.path.join(env['PROJECT_DIR'], 'K40_Integration', 'User', 'API'),
    os.path.join(env['PROJECT_DIR'], 'K40_Integration', 'User', 'API', 'UI'),
    os.path.join(env['PROJECT_DIR'], 'K40_Integration', 'User', 'Menu'),
    os.path.join(env['PROJECT_DIR'], 'K40_Integration', 'User', 'Hal'),
    os.path.join(env['PROJECT_DIR'], 'K40_Integration', 'User', 'Hal', 'MKS'),
    os.path.join(env['PROJECT_DIR'], 'K40_Integration', 'User', 'Fatfs'),
    os.path.join(env['PROJECT_DIR'], 'Middlewares', 'Config'),
    os.path.join(env['PROJECT_DIR'], 'Middlewares', 'ST', 'STM32_USB_Host_Library', 'Core', 'Inc'),
    ])

env.Append(
  CFLAGS=['-mcpu=cortex-m4',
    '-mthumb',
    '-ffunction-sections',
    '-fdata-sections',
    '-nostdlib',
    '-std=gnu11',
    "-fmerge-constants",
    # '-funwind-tables',
    # '-fasynchronous-unwind-tables',
    "--param",
    "max-inline-insns-single=500",
    "-mfpu=fpv4-sp-d16", "-mfloat-abi=hard",
    "--specs=nano.specs",
  ],
    
  ASFLAGS=[
    "-x", "assembler-with-cpp",
    '-mcpu=cortex-m4',
    '-mthumb',
    "-mfpu=fpv4-sp-d16", "-mfloat-abi=hard",
    "--specs=nano.specs",
  ],

  CXXFLAGS=[
      "-fpermissive",
      "-Wno-register",
      "-std=gnu++11",
      "-fno-rtti",
      "-fno-exceptions",
      "-fno-threadsafe-statics",
      "-fno-use-cxa-atexit",
  ],

  LINKFLAGS=[
      "-mthumb",
      "-mcpu=cortex-m4",
      "-mfpu=fpv4-sp-d16", "-mfloat-abi=hard",
      "--specs=nano.specs",
      "-Wl,--check-sections",
      "-Wl,--unresolved-symbols=report-all",
      "-Wl,--warn-common",
      "-Wl,--warn-section-align",
      "-Wl,--warn-unresolved-symbols",
  ],

  LIBS=["arm_cortexM4lf_math", "GUI"],

  LIBPATH=[os.path.join(env['PROJECT_DIR'], 'Src', 'pio', 'libs')]
)
env.Append(CXXFLAGS=env['CFLAGS'])

env.Prepend(LINKFLAGS=['-T', "Src/pio/ldscript.ld"])
