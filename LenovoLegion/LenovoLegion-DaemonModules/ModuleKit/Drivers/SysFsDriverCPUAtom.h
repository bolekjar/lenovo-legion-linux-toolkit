// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright Jaroslav Bolek 2025
 *
 * Author(s):
 *   Jaroslav Bolek <jaroslav.bolek@gmail.com>
 */
#pragma once

#include "../SysFsDriver.h"
#include "SysFsDriverCPUCore.h"



namespace LenovoLegionDaemon::Kit {


class SysFsDriverCPUAtom : public SysFsDriver
{

public:

    // The view of the driver: the CPUs of the E-cores (the same as of the P-cores)
    using View = SysFsDriverCPUCore::CPUs;

public:

    SysFsDriverCPUAtom();


    ~SysFsDriverCPUAtom() override = default;


    /*
     * Init Driver
     */
    virtual void init() override;


    /*
     * Driver name, system driver __ prefix is used to mark  system driver no modprobe loadable
     */
    static constexpr const char* DRIVER_NAME =  "__cpu_atom__";
};

}
