;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
;; SPDX-FileCopyrightText: Copyright 2018 yuzu Emulator Project
;; SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later

(defconstructor "IManagerForSystemService"
  :namespace "Service::Account"
  :parameters ("Core::System& system_" "Common::UUID uuid")
  :initializers ("ServiceFramework{system_, \"IManagerForSystemService\"}" "account_id{uuid}")
  (register "nn::account::baas::IManagerForSystemService"
    (0 (d "CheckAvailability"))
    (1 (d "GetAccountId"))
    (3 (d "LoadIdTokenCacheDeprecated"))
    (4 (d "LoadIdTokenCache"))
    (143 (d "GetNetworkServiceLicenseCacheEx"))))

(defconstructor "IFloatingRegistrationRequest"
  :namespace "Service::Account"
  :parameters ("Core::System& system_" "Common::UUID")
  :initializers ("ServiceFramework{system_, \"IFloatingRegistrationRequest\"}")
  (register "nn::account::baas::IFloatingRegistrationRequest"))

(defconstructor "IAdministrator"
  :namespace "Service::Account"
  :parameters ("Core::System& system_" "Common::UUID")
  :initializers ("ServiceFramework{system_, \"IAdministrator\"}")
  (register "nn::account::baas::IAdministrator"
    (250 "IsLinkedWithNintendoAccount")))

(defconstructor "IAuthorizationRequest"
  :namespace "Service::Account"
  :parameters ("Core::System& system_" "Common::UUID")
  :initializers ("ServiceFramework{system_, \"IAuthorizationRequest\"}")
  (register "nn::account::nas::IAuthorizationRequest"))

(defconstructor "IOAuthProcedure"
  :namespace "Service::Account"
  :parameters ("Core::System& system_" "Common::UUID")
  :initializers ("ServiceFramework{system_, \"IOAuthProcedure\"}")
  (register "nn::account::http::IOAuthProcedure"))

(defconstructor "IOAuthProcedureForExternalNsa"
  :namespace "Service::Account"
  :parameters ("Core::System& system_" "Common::UUID")
  :initializers ("ServiceFramework{system_, \"IOAuthProcedureForExternalNsa\"}")
  (register "nn::account::nas::IOAuthProcedureForExternalNsa"))

(defconstructor "IOAuthProcedureForNintendoAccountLinkage"
  :namespace "Service::Account"
  :parameters ("Core::System& system_" "Common::UUID")
  :initializers ("ServiceFramework{system_, \"IOAuthProcedureForNintendoAccountLinkage\"}")
  (register "nn::account::nas::IOAuthProcedureForNintendoAccountLinkage"))

(defconstructor "INotifier"
  :namespace "Service::Account"
  :parameters ("Core::System& system_" "Common::UUID")
  :initializers ("ServiceFramework{system_, \"INotifier\"}")
  (register "nn::account::detail::INotifier"))

(defconstructor "ISessionObject"
  :namespace "Service::Account"
  :parameters ("Core::System& system_" "Common::UUID")
  :initializers ("ServiceFramework{system_, \"ISessionObject\"}")
  (register "nn::account::detail::ISessionObject"))

(defconstructor "IGuestLoginRequest"
  :namespace "Service::Account"
  :parameters ("Core::System& system_" "Common::UUID")
  :initializers ("ServiceFramework{system_, \"IGuestLoginRequest\"}")
  (register "nn::account::baas::IGuestLoginRequest"))

(defconstructor "IManagerForApplication"
  :namespace "Service::Account"
  :parameters ("Core::System& system_" "const std::shared_ptr<ProfileManager>& profile_manager_")
  :initializers ("ServiceFramework{system_, \"IManagerForApplication\"}" "ensure_token_id{std::make_shared<EnsureTokenIdCacheAsyncInterface>(system)}" "profile_manager{profile_manager_}")
  (register "nn::account::baas::IManagerForApplication"
    (0 "CheckAvailability")
    (1 "GetAccountId")
    (2 "EnsureIdTokenCacheAsync")
    (3 "LoadIdTokenCacheDeprecated")
    (4 "LoadIdTokenCache")
    (130 "GetNintendoAccountUserResourceCacheForApplication")
    (136 "GetNintendoAccountUserResourceCacheForApplication")
    (150 "StubReplyInterface")
    (160 "StoreOpenContext")
    (170 "StubReplyInterface")))

(defconstructor "IAsyncNetworkServiceLicenseKindContext"
  :namespace "Service::Account"
  :parameters ("Core::System& system_" "Common::UUID")
  :initializers ("ServiceFramework{system_, \"IAsyncNetworkServiceLicenseKindContext\"}")
  (register "nn::account::detail::IAsyncNetworkServiceLicenseKindContext"))

(defconstructor "IOAuthProcedureForUserRegistration"
  :namespace "Service::Account"
  :parameters ("Core::System& system_" "Common::UUID")
  :initializers ("ServiceFramework{system_, \"IOAuthProcedureForUserRegistration\"}")
  (register "nn::account::nas::IOAuthProcedureForUserRegistration"))

(defconstructor "DAUTH_O"
  :namespace "Service::Account"
  :parameters ("Core::System& system_" "Common::UUID")
  :initializers ("ServiceFramework{system_, \"dauth:o\"}")
  (register "nn::dauth::detail::IService"))

(defconstructor "IAsyncResult"
  :namespace "Service::Account"
  :parameters ("Core::System& system_" "Common::UUID")
  :initializers ("ServiceFramework{system_, \"IAsyncResult\"}")
  (register "nn::olsc::srv::IAsyncResult"))

(defconstructor "DAUTH_0"
  :namespace "Service::Account"
  :parameters ("Core::System& system_")
  :initializers ("ServiceFramework{system_, \"dauth:0\"}")
  (register "nn::dauth::detail::IService"))
