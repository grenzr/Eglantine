;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-FileCopyrightText: Copyright 2017-2018 libnx Authors
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later AND ISC

(defconstructor "BSDCFG"
  :namespace "Service::Sockets"
  :parameters ("Core::System& system_" "const char* name")
  :initializers ("ServiceFramework{system_, name}")
  (register "nn::bsdsocket::cfg::ServerInterface"
    (0 "StubReplyZeroed")
    (1 "StubReplyZeroed")
    (2 "StubReplyZeroed")
    (3 "StubReplyZeroed")
    (4 "StubReplyZeroed")
    (5 "StubReplyZeroed")
    (6 "StubReplyZeroed")
    (7 "StubReplyZeroed")
    (8 "StubReplyZeroed")
    (9 "StubReplyZeroed")
    (10 "StubReplyZeroed")
    (11 "StubReplyZeroed")
    (12 "StubReplyZeroed")
    (13 "StubReplyZeroed")
    (14 "StubReplyZeroed")
    (15 "StubReplyZeroed")
    (16 "StubReplyZeroed")
    (100 "StubReplyZeroed")
    (101 "StubReplyZeroed")
    (102 "StubReplyZeroed")
    (103 "StubReplyZeroed")
    (104 "StubReplyZeroed")))

(defconstructor "BSD_NU"
  :namespace "Service::Sockets"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"bsd:nu\"}")
  (register "nn::anif::detail::ISfUserServiceCreator"))

(defconstructor "NSD"
  :namespace "Service::Sockets"
  :parameters ("Core::System& system_" "const char* name")
  :initializers ("ServiceFramework{system_, name}")
  (register "nn::nsd::detail::IManager"
    (11 "GetEnvironmentIdentifier")
    (15 "SetChangeEnvironmentIdentifierDisabled")
    (20 "Resolve")
    (21 "ResolveEx")
    (100 "GetApplicationServerEnvironmentType")))

(defconstructor "SFDNSRES"
  :namespace "Service::Sockets"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"sfdnsres\"}")
  (register "nn::socket::resolver::IResolver"
    (2 "GetHostByNameRequest")
    (5 "GetGaiStringErrorRequest")
    (6 "GetAddrInfoRequest")
    (10 "GetHostByNameRequestWithOptions")
    (12 "GetAddrInfoRequestWithOptions")
    (14 "ResolverSetOptionRequest")))

(defconstructor "DNS_PRIV"
  :namespace "Service::Sockets"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"dns:priv\"}")
  (register "nn::socket::resolver::IPrivateResolver"))

(defconstructor "ETHC_C"
  :namespace "Service::Sockets"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ethc:c\"}")
  (register "nn::eth::sf::IEthInterface"))

(defconstructor "ETHC_I"
  :namespace "Service::Sockets"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"ethc:i\"}")
  (register "nn::eth::sf::IEthInterfaceGroup"))

(defconstructor "ISfDriverServiceCreator"
  :namespace "Service::Sockets"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"eth:nd\"}")
  (register "nn::anif::detail::ISfDriverServiceCreator"))
