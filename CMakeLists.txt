# Copyright 2020, 2021 Peter Dimov
# Distributed under the Boost Software License, Version 1.0.
# https://www.boost.org/LICENSE_1_0.txt

cmake_minimum_required(VERSION 3.5...3.16)

project(boost_context VERSION "${BOOST_SUPERPROJECT_VERSION}" LANGUAGES CXX)

list(APPEND CMAKE_MODULE_PATH ${boost_context_SOURCE_DIR}/cmake)

# Build features

## Binary format

if(WIN32 OR CYGWIN)
  set(_default_binfmt pe)
elseif(APPLE)
  set(_default_binfmt mach-o)
else()
  set(_default_binfmt elf)
endif()

set(BOOST_CONTEXT_BINARY_FORMAT "${_default_binfmt}" CACHE STRING "Boost.Context binary format (elf, mach-o, pe, xcoff)")
set_property(CACHE BOOST_CONTEXT_BINARY_FORMAT PROPERTY STRINGS elf mach-o pe xcoff)

unset(_default_binfmt)

## ABI

math(EXPR _bits "${CMAKE_SIZEOF_VOID_P}*8")

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^[Aa][Rr][Mm]" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
  set(_default_abi aapcs)
elseif(WIN32 OR CYGWIN)
  set(_default_abi ms)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^mips")
  if(_bits EQUAL 32)
    set(_default_abi o32)
  else()
    set(_default_abi n64)
  endif()
else()
  set(_default_abi sysv)
endif()

set(BOOST_CONTEXT_ABI "${_default_abi}" CACHE STRING "Boost.Context ABI (aapcs, eabi, ms, n32, n64, o32, o64, sysv, x32)")
set_property(CACHE BOOST_CONTEXT_ABI PROPERTY STRINGS aapcs eabi ms n32 n64 o32 o64 sysv x32)

unset(_default_abi)

## Arch-and-model

set(_all_archs alpha arm arm64 e2k loongarch64 mips32 mips64 ppc32 ppc64 riscv64 s390x sparc64 i386 x86_64 combined)

# Try at start to auto determine arch from CMake.
if(CMAKE_SYSTEM_PROCESSOR IN_LIST _all_archs)
  set(_default_arch ${CMAKE_SYSTEM_PROCESSOR})
elseif(_bits EQUAL 32)
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "^[Aa][Rr][Mm]")
    set(_default_arch arm)
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^mips")
    set(_default_arch mips32)
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(powerpc|ppc32)")
    set(_default_arch ppc32)
  else()
    set(_default_arch i386)
  endif()
else()
  if(CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64" OR
    CMAKE_SYSTEM_PROCESSOR MATCHES "^[Aa][Rr][Mm]") # armv8
    set(_default_arch arm64)
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^[Ee]2[Kk]")
    set(_default_arch e2k)
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^mips")
    set(_default_arch mips64)
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(powerpc|ppc64)")
    set(_default_arch ppc64)
  else()
    set(_default_arch x86_64)
  endif()
endif()

set(BOOST_CONTEXT_ARCHITECTURE "${_default_arch}" CACHE STRING "Boost.Context architecture (alpha, arm, arm64, e2k, loongarch64, mips32, mips64, ppc32, ppc64, riscv64, s390x, sparc64, i386, x86_64, combined)")
set_property(CACHE BOOST_CONTEXT_ARCHITECTURE PROPERTY STRINGS ${_all_archs})

unset(_all_archs)
unset(_bits)
unset(_default_arch)

## Assembler type

if(MSVC AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
  if(BOOST_CONTEXT_ARCHITECTURE STREQUAL arm64 OR BOOST_CONTEXT_ARCHITECTURE STREQUAL arm)
    set(_default_asm armasm)
  else()
    set(_default_asm masm)
  endif()
elseif(BOOST_CONTEXT_ARCHITECTURE STREQUAL arm64 AND MINGW)
  set(_default_asm armclang)
else()
  set(_default_asm gas)
endif()

set(BOOST_CONTEXT_ASSEMBLER "${_default_asm}" CACHE STRING "Boost.Context assembler (masm, gas, armasm, armclang)")
set_property(CACHE BOOST_CONTEXT_ASSEMBLER PROPERTY STRINGS masm gas armasm armclang)

unset(_default_asm)

## Assembler source suffix

if(BOOST_CONTEXT_ASSEMBLER STREQUAL armclang)
  set(_default_ext .S)
elseif(BOOST_CONTEXT_BINARY_FORMAT STREQUAL pe)
  set(_default_ext .asm)
elseif(BOOST_CONTEXT_ASSEMBLER STREQUAL gas)
  set(_default_ext .S)
else()
  set(_default_ext .asm)
endif()

set(BOOST_CONTEXT_ASM_SUFFIX "${_default_ext}" CACHE STRING "Boost.Context assembler source suffix (.asm, .S)")
set_property(CACHE BOOST_CONTEXT_ASM_SUFFIX PROPERTY STRINGS .asm .S)

unset(_default_ext)

## Implementation

if(BOOST_CONTEXT_ARCHITECTURE STREQUAL e2k)
  set(_default_impl ucontext)
else()
  set(_default_impl fcontext)
endif()

set(BOOST_CONTEXT_IMPLEMENTATION "${_default_impl}" CACHE STRING "Boost.Context implementation (fcontext, ucontext, winfib, inline-asm)")
set_property(CACHE BOOST_CONTEXT_IMPLEMENTATION PROPERTY STRINGS fcontext ucontext winfib inline-asm)

unset(_default_impl)

#

message(STATUS "Boost.Context: "
  "architecture ${BOOST_CONTEXT_ARCHITECTURE}, "
  "binary format ${BOOST_CONTEXT_BINARY_FORMAT}, "
  "ABI ${BOOST_CONTEXT_ABI}, "
  "assembler ${BOOST_CONTEXT_ASSEMBLER}, "
  "suffix ${BOOST_CONTEXT_ASM_SUFFIX}, "
  "implementation ${BOOST_CONTEXT_IMPLEMENTATION}")

# The inline assembly implementation exists for the SysV ELF architectures, the PowerPC
# targets (SysV ELF/XCOFF/Mach-O: ppc32, ppc64), the x86 targets (SysV ELF, x86_64 x32
# ELF, x86_64 SysV Mach-O, x86_64/i386 MS PE), the combined Mach-O target, the ARM AAPCS
# targets (arm ELF, arm64 ELF/Mach-O/PE) and the MIPS targets (mips32 o32 ELF, mips64 n64
# ELF).
if(BOOST_CONTEXT_IMPLEMENTATION STREQUAL "inline-asm")
  set(_inline_asm_archs riscv64 s390x sparc64 alpha loongarch64)
  set(_inline_asm_x86_targets x86_64/sysv/elf i386/sysv/elf x86_64/sysv/mach-o x86_64/ms/pe i386/ms/pe x86_64/x32/elf)
  if(BOOST_CONTEXT_ARCHITECTURE IN_LIST _inline_asm_archs)
    if(NOT (BOOST_CONTEXT_ABI STREQUAL sysv AND BOOST_CONTEXT_BINARY_FORMAT STREQUAL elf AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"))
      message(FATAL_ERROR "Boost.Context: implementation inline-asm on ${BOOST_CONTEXT_ARCHITECTURE} requires sysv/elf with GCC or Clang")
    endif()
    if(BOOST_CONTEXT_ARCHITECTURE STREQUAL alpha AND NOT CMAKE_CXX_COMPILER_ID STREQUAL GNU)
      message(FATAL_ERROR "Boost.Context: implementation inline-asm on alpha requires GCC")
    endif()
  elseif(BOOST_CONTEXT_ARCHITECTURE STREQUAL ppc32 OR BOOST_CONTEXT_ARCHITECTURE STREQUAL ppc64)
    if(NOT BOOST_CONTEXT_ABI STREQUAL sysv)
      message(FATAL_ERROR "Boost.Context: implementation inline-asm on ${BOOST_CONTEXT_ARCHITECTURE} requires abi sysv (got ${BOOST_CONTEXT_ABI})")
    endif()
    if(BOOST_CONTEXT_BINARY_FORMAT STREQUAL elf OR BOOST_CONTEXT_BINARY_FORMAT STREQUAL xcoff)
      if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        message(FATAL_ERROR "Boost.Context: implementation inline-asm on ${BOOST_CONTEXT_ARCHITECTURE} with binary format ${BOOST_CONTEXT_BINARY_FORMAT} requires GCC or Clang (got ${CMAKE_CXX_COMPILER_ID})")
      endif()
    elseif(BOOST_CONTEXT_BINARY_FORMAT STREQUAL "mach-o")
      if(NOT CMAKE_CXX_COMPILER_ID STREQUAL GNU)
        message(FATAL_ERROR "Boost.Context: implementation inline-asm on ${BOOST_CONTEXT_ARCHITECTURE} with binary format mach-o requires GCC (got ${CMAKE_CXX_COMPILER_ID})")
      endif()
    else()
      message(FATAL_ERROR "Boost.Context: implementation inline-asm on ${BOOST_CONTEXT_ARCHITECTURE} supports binary formats elf, xcoff or mach-o (got ${BOOST_CONTEXT_BINARY_FORMAT})")
    endif()
  elseif(BOOST_CONTEXT_ARCHITECTURE STREQUAL x86_64 OR BOOST_CONTEXT_ARCHITECTURE STREQUAL i386)
    set(_inline_asm_target "${BOOST_CONTEXT_ARCHITECTURE}/${BOOST_CONTEXT_ABI}/${BOOST_CONTEXT_BINARY_FORMAT}")
    if(NOT _inline_asm_target IN_LIST _inline_asm_x86_targets)
      message(FATAL_ERROR "Boost.Context: implementation inline-asm does not support ${_inline_asm_target} (supported: ${_inline_asm_x86_targets})")
    endif()
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
      message(FATAL_ERROR "Boost.Context: implementation inline-asm on ${BOOST_CONTEXT_ARCHITECTURE} requires GCC or Clang (got ${CMAKE_CXX_COMPILER_ID})")
    endif()
  elseif(BOOST_CONTEXT_ARCHITECTURE STREQUAL combined)
    if(NOT (BOOST_CONTEXT_BINARY_FORMAT STREQUAL "mach-o" AND CMAKE_CXX_COMPILER_ID MATCHES "Clang"))
      message(FATAL_ERROR "Boost.Context: implementation inline-asm on combined requires binary format mach-o and Clang (got ${BOOST_CONTEXT_BINARY_FORMAT}, ${CMAKE_CXX_COMPILER_ID})")
    endif()
  elseif(BOOST_CONTEXT_ARCHITECTURE STREQUAL arm)
    if(NOT BOOST_CONTEXT_ABI STREQUAL aapcs)
      message(FATAL_ERROR "Boost.Context: implementation inline-asm on arm requires abi aapcs (got ${BOOST_CONTEXT_ABI})")
    endif()
    if(NOT BOOST_CONTEXT_BINARY_FORMAT STREQUAL elf)
      message(FATAL_ERROR "Boost.Context: implementation inline-asm on arm with abi aapcs supports only binary format elf (got ${BOOST_CONTEXT_BINARY_FORMAT})")
    endif()
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
      message(FATAL_ERROR "Boost.Context: implementation inline-asm on arm requires GCC or Clang (got ${CMAKE_CXX_COMPILER_ID})")
    endif()
  elseif(BOOST_CONTEXT_ARCHITECTURE STREQUAL arm64)
    if(NOT BOOST_CONTEXT_ABI STREQUAL aapcs)
      message(FATAL_ERROR "Boost.Context: implementation inline-asm on arm64 requires abi aapcs (got ${BOOST_CONTEXT_ABI})")
    endif()
    if(BOOST_CONTEXT_BINARY_FORMAT STREQUAL elf)
      if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        message(FATAL_ERROR "Boost.Context: implementation inline-asm on arm64 with binary format elf requires GCC or Clang (got ${CMAKE_CXX_COMPILER_ID})")
      endif()
    elseif(BOOST_CONTEXT_BINARY_FORMAT STREQUAL "mach-o" OR BOOST_CONTEXT_BINARY_FORMAT STREQUAL pe)
      if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "Boost.Context: implementation inline-asm on arm64 with binary format ${BOOST_CONTEXT_BINARY_FORMAT} requires Clang (got ${CMAKE_CXX_COMPILER_ID})")
      endif()
    else()
      message(FATAL_ERROR "Boost.Context: implementation inline-asm on arm64 with abi aapcs supports binary formats elf, mach-o or pe (got ${BOOST_CONTEXT_BINARY_FORMAT})")
    endif()
  elseif(BOOST_CONTEXT_ARCHITECTURE STREQUAL mips32 OR BOOST_CONTEXT_ARCHITECTURE STREQUAL mips64)
    if(BOOST_CONTEXT_ARCHITECTURE STREQUAL mips32)
      set(_inline_asm_mips_abi o32)
    else()
      set(_inline_asm_mips_abi n64)
    endif()
    if(NOT (BOOST_CONTEXT_ABI STREQUAL "${_inline_asm_mips_abi}" AND BOOST_CONTEXT_BINARY_FORMAT STREQUAL elf AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"))
      message(FATAL_ERROR "Boost.Context: implementation inline-asm on ${BOOST_CONTEXT_ARCHITECTURE} requires ${_inline_asm_mips_abi}/elf with GCC or Clang (got ${BOOST_CONTEXT_ABI}/${BOOST_CONTEXT_BINARY_FORMAT}, ${CMAKE_CXX_COMPILER_ID})")
    endif()
  else()
    message(FATAL_ERROR "Boost.Context: implementation inline-asm is not supported for architecture ${BOOST_CONTEXT_ARCHITECTURE} (requires sysv/elf, sysv/xcoff or sysv/mach-o on ppc32/ppc64, sysv/elf on riscv64, s390x, sparc64, alpha or loongarch64, o32/elf on mips32, n64/elf on mips64, aapcs on arm/arm64, combined mach-o with Clang, or one of: ${_inline_asm_x86_targets})")
  endif()
  unset(_inline_asm_archs)
  unset(_inline_asm_x86_targets)
  unset(_inline_asm_target)
  unset(_inline_asm_mips_abi)
endif()

# Enable the right assembler
set(ASM_LANGUAGE)
if(BOOST_CONTEXT_IMPLEMENTATION STREQUAL "fcontext")
  if(BOOST_CONTEXT_ASSEMBLER STREQUAL gas OR BOOST_CONTEXT_ASSEMBLER STREQUAL armclang)
    if(CMAKE_CXX_PLATFORM_ID MATCHES "Cygwin")
      set(ASM_LANGUAGE ASM-ATT)
    else()
      set(ASM_LANGUAGE ASM)
    endif()
  elseif(BOOST_CONTEXT_ASSEMBLER STREQUAL armasm)
    if(MSVC)
      set(ASM_LANGUAGE ASM_MARMASM)
    else()
      set(ASM_LANGUAGE ASM_ARMASM)
    endif()
  else()
    set(ASM_LANGUAGE ASM_MASM)
  endif()
endif()

# Choose .asm sources

if(BOOST_CONTEXT_BINARY_FORMAT STREQUAL mach-o)
  set(BOOST_CONTEXT_BINARY_FORMAT macho)
endif()

set(_asm_suffix ${BOOST_CONTEXT_ARCHITECTURE}_${BOOST_CONTEXT_ABI}_${BOOST_CONTEXT_BINARY_FORMAT}_${BOOST_CONTEXT_ASSEMBLER}${BOOST_CONTEXT_ASM_SUFFIX})

set(ASM_SOURCES
  src/asm/make_${_asm_suffix}
  src/asm/jump_${_asm_suffix}
  src/asm/ontop_${_asm_suffix}
)

unset(_asm_suffix)

#

if(BOOST_CONTEXT_IMPLEMENTATION STREQUAL "fcontext")

  set(IMPL_SOURCES ${ASM_SOURCES} src/fcontext.cpp)

  if(BOOST_CONTEXT_ASSEMBLER STREQUAL masm)

    set_property(SOURCE ${ASM_SOURCES} APPEND PROPERTY COMPILE_OPTIONS "/nologo")

    if(MSVC AND NOT(MSVC_VERSION LESS 1936) AND NOT(CMAKE_CXX_SIMULATE_VERSION))
      set_property(SOURCE ${ASM_SOURCES} APPEND PROPERTY COMPILE_OPTIONS "/quiet")
    endif()

    if(BOOST_CONTEXT_ARCHITECTURE STREQUAL i386)
      set_property(SOURCE ${ASM_SOURCES} APPEND PROPERTY COMPILE_OPTIONS "/safeseh")
    endif()

  # armasm doesn't support most of these options
  elseif(NOT BOOST_CONTEXT_ASSEMBLER STREQUAL armasm) # masm
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
      set_property(SOURCE ${ASM_SOURCES} APPEND PROPERTY COMPILE_OPTIONS "-x" "assembler-with-cpp")
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
      set_property(SOURCE ${ASM_SOURCES} APPEND PROPERTY COMPILE_OPTIONS "-Wno-unused-command-line-argument")
    endif()
  endif() # masm

  enable_language(${ASM_LANGUAGE})
  set_source_files_properties(${ASM_SOURCES} PROPERTIES LANGUAGE ${ASM_LANGUAGE})
elseif(BOOST_CONTEXT_IMPLEMENTATION STREQUAL "inline-asm")
  set(IMPL_SOURCES src/fcontext.cpp)
else()
  set(IMPL_SOURCES
    src/continuation.cpp
    src/fiber.cpp
  )
endif()

if(WIN32 AND NOT CMAKE_CXX_PLATFORM_ID MATCHES "Cygwin")
  set(STACK_TRAITS_SOURCES
    src/windows/stack_traits.cpp
  )
else()
  set(STACK_TRAITS_SOURCES
    src/posix/stack_traits.cpp
  )
endif()

add_library(boost_context
  ${IMPL_SOURCES}
  ${STACK_TRAITS_SOURCES}
)

add_library(Boost::context ALIAS boost_context)

target_include_directories(boost_context PUBLIC include)

target_link_libraries(boost_context
  PUBLIC
    Boost::assert
    Boost::config
    Boost::core
    Boost::mp11
    Boost::pool
    Boost::predef
    Boost::smart_ptr
)

# ATTENTION. Some assemblers are picky to get --defsym,KEY=VALUE pairs where '=' is non-optional!
# Be sure all defines have the '=' character. Overkill solution: always put '=' throughout this module.

target_compile_definitions(boost_context
  PUBLIC BOOST_CONTEXT_NO_LIB=
  PRIVATE BOOST_CONTEXT_SOURCE=
)

if(BUILD_SHARED_LIBS)
  target_compile_definitions(boost_context PUBLIC BOOST_CONTEXT_DYN_LINK= BOOST_CONTEXT_EXPORT=EXPORT)
else()
  target_compile_definitions(boost_context PUBLIC BOOST_CONTEXT_STATIC_LINK= BOOST_CONTEXT_EXPORT=)
endif()

if(BOOST_CONTEXT_IMPLEMENTATION STREQUAL "ucontext")
  target_compile_definitions(boost_context PUBLIC BOOST_USE_UCONTEXT=)
endif()

if(BOOST_CONTEXT_IMPLEMENTATION STREQUAL "winfib")
  target_compile_definitions(boost_context PUBLIC BOOST_USE_WINFIB=)
endif()

if(BOOST_CONTEXT_IMPLEMENTATION STREQUAL "inline-asm")
  target_compile_definitions(boost_context PUBLIC BOOST_USE_INLINE_ASM=)
endif()

if(BUILD_TESTING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/test/CMakeLists.txt")

  add_subdirectory(test)

endif()
