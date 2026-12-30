;; SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
;; SPDX-License-Identifier: GPL-3.0-or-later

(deferror username-not-valid
  "Username is not valid. Must be 4 to 20 alphanumeric characters.")
(deferror roomname-not-valid
  "Room name is not valid. Must be 4 to 20 alphanumeric characters.")
(deferror username-not-valid-server
  "Username is already in use or not valid. Please choose another.")
(deferror ip-address-not-valid "IP is not a valid IPv4 address.")
(deferror port-not-valid "Port must be a number between 0 to 65535.")
(deferror game-not-selected
  "You must choose a Preferred Game to host a room. If you do not have any games in your game list yet, add a game folder by clicking on the plus icon in the game list.")
(deferror no-internet
  "Unable to find an internet connection. Check your internet settings.")
(deferror unable-to-connect
  "Unable to connect to the host. Verify that the connection settings are correct. If you still cannot connect, contact the room host and verify that the host is properly configured with the external port forwarded.")
(deferror room-is-full "Unable to connect to the room because it is already full.")
(deferror could-not-create-room
  "Creating a room failed. Please retry. Restarting Eglantine might be necessary.")
(deferror host-banned
  "The host of the room has banned you. Speak with the host to unban you or try a different room.")
(deferror wrong-version
  "Version mismatch! Please update to the latest version of Eglantine. If the problem persists, contact the room host and ask them to update the server.")
(deferror wrong-password "Incorrect password.")
(deferror generic-error
  "An unknown error occurred. If this error continues to occur, please open an issue")
(deferror lost-connection "Connection to room lost. Try to reconnect.")
(deferror host-kicked "You have been kicked by the room host.")
(deferror ip-collision "IP address is already in use. Please choose another.")
(deferror permission-denied "You do not have enough permission to perform this action.")
(deferror no-such-user
  "The user you are trying to kick/ban could not be found.
They may have left the room.")
(deferror no-interface-selected
  "No valid network interface is selected.
Please go to Configure -> System -> Network and make a selection.")

(defroomerror "LostConnection" lost-connection)
(defroomerror "HostKicked" host-kicked)
(defroomerror "UnknownError" unable-to-connect)
(defroomerror "NameCollision" username-not-valid-server)
(defroomerror "IpCollision" ip-collision)
(defroomerror "WrongVersion" wrong-version)
(defroomerror "WrongPassword" wrong-password)
(defroomerror "CouldNotConnect" unable-to-connect)
(defroomerror "RoomIsFull" room-is-full)
(defroomerror "HostBanned" host-banned)
(defroomerror "PermissionDenied" permission-denied)
(defroomerror "NoSuchUser" no-such-user)

(defwarning game-running
  :title "Game already running"
  :text "Joining a room when the game is already running is discouraged and can cause the room feature not to work correctly.
Proceed anyway?")
(defwarning close-room
  :title "Leave Room"
  :text "You are about to close the room. Any network connections will be closed.")
(defwarning disconnect
  :title "Disconnect"
  :text "You are about to leave the room. Any network connections will be closed.")

(defdefaultname "Eglantine" :shipped-as-nickname t)
(defdefaultname "Eden" :shipped-as-nickname t)
(defdefaultname "Lichii")
(defdefaultname "Suyu")
(defdefaultname "Citron")
(defdefaultname "Yuzu")
(defdefaultname "Torzu")
(defdefaultname "Sudachii")
