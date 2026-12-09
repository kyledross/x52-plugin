### Intro

This will be a C++ native X-Plane plugin for the Logitech G Saitek X52 Pro Flight Control System Controller.  Under normal circumstances, the buttons of this controller (all of them, from the ones on the joystick to the ones on the throttle and throttle base) would be directly mapped in the X-Plane settings.  However, this joystick has a selector (called the mode selector switch) that basically acts as a mode selector, which can function as a way to extend the mapping of all of the buttons into one of three sets of mappings.  In addition, there is a "pinky shift" button, which effectively creates a shifted state for every button in every mode.  And, of course, this can vary based on the aircraft being flown.  As you can see, this can get complicated and deep.

I would ultimately like to have a plugin that can enable the user to map buttons on the controllers to commands or dataref values in X-Plane using the X-Plane SDK.

### Plug-in functionality

The plugin will map button presses on the controller to one of a few behaviors:
1. call an x-plane command
2. set a dataref to a static value
3. increment or decrement a dataref by a given amount

Each of these can be different depending on the mode the mode selector is in.
Each of these can be different depending on whether the pinky shift is depressed or not.
So, this builds essentially a matrix:

#### Example matrix:

Mode #, Shifted, Behavior type, Command or dataref, value, optional min, optional max
1, False, command, <x-plane command>, <empty for commands>
1, True, command, <another x-plane command>, <empty>
2, False, set_dataref, <x-plane dataref>, <static value to set it to>
2, True, set_dataref, <another x-plane dataref>, <static value to set it to>
3, False, adjust_dataref, <x-plane dataref>, <static value increment or decrement with>, 
3, True, adjust_dataref, <another x-plane dataref>, <static value to set it to>

#### Behaviors

command = calls a command on the x-plane sdk.  Requires the command to be specified.  Commands to choose from can be found in the X-Plane 12/Resources/plugins/Commands.txt file.
set_dataref = sets a dataref to a static value.  Requires the dataref and value to be specified.  Datarefs to choose from can be found in the X-Plane 12/Resources/plugins/DataRefs.txt file.
adjust_dataref = adds a value to a dataref.  Requires the dataref and value (+/-) to be specified.  If an option min is given, the value cannot be set that would exceed that limit.  The same for the optional max.


Every group of mappings should be saved (and applied) under whatever Active Profile is being used in the simulator for the flight.  In this manner, if the user has chosed a profile in the X-Plane settings, then the same profile for the X52 Pro mappings will be used.

There is a PDF in the knowledge directory in this project that explains how the display, button info (clutch), and general operation works.  We should mimic that to the best that we can.  Refer to that manual as a guide for some of the behaviors.

The plugin should also have a UI that allows the same adjustments for MFD brightness and LED colors.  I do not have the technical specs of how to control that, so you will need to do some research to find that.  Apparently these are well-documented on the web in other open source projects.

### UI

There should be an entry in the plugins menu in the simulator called X52 Pro Config.  Clicking that opens the configuration/mapping UI.

The UI can get quite tricky.  I believe the latest X-Plane version and SDK support browser windows.  Investigate that, and if we can utilize that for the mappings UI.

The UI should be in tabs.

Three should be an MFD tab where the MFD can be configured.  For now, that should be just a brightness slider.

There should be an LEDs tab.  Each configurable LED should be able to have one of the available colors (I do not know if these are RGB-addressable... if not, use whatever colors the controller supports... if it is addressable, offer the ROYGBIV colors, along with white and off.)

There should be a buttons tab.  In this tab will be the following:

The UI should have at the top the name of the Active Profile that is in-effect.
The UI should essentially be a grid of:

Button, Mode, Shifted (drop-down list of True.False), Description, , command-type (drop-down list), command (drop-down list from the command text file) or dataref(drop-down list from the dataref text file), value (if dataref), min (if appropriate), max (if appropriate)

When the user presses a button while this UI is up, either:
(a) a new row is created with the Button number, current Mode set, and shift state, or
(b) the existing row for that button number, mode, and shift state is brought into view and highlighted

The user can then choose the command type, command or dataref, and type in values.

### General design

The plugin should be resilient to the controller being absent, disconnected, and reconnected at any time.

The mappings should be saved into json in a subdirectory where the plugin runs, and should be named by the X-Plane Active Profile under which it applies.  Each of these will be called the Active Profile Mappings (APM for short).

When the active profile in the simulator changes, the appropriate APM should be loaded.  If there is no APM for it, a blank stubbed-out APM should be created.

### Other requirements

Any code that is borrowed from other projects must be documented in a LICENSES file, with the name of the project, the url to the project, the license type, and a complete copy of their license.  If there are any stipulations in their license (like the inclusions of a NOTICE file, for example), those stipulations must also be followed.  If anything is out of the ordinary, let me know.


