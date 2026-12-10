# Vrijstad 3D

Een kleine, originele stads-game in C++17 met de native Windows API en Vulkan 1.4. De stad gebruikt geen externe game-assets.

## Bouwen en starten

Installeer [MSYS2](https://www.msys2.org/) en start daarna de **UCRT64-terminal**. Installeer daar de compiler:

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-gcc
```

Installeer ook het [Vulkan 1.4 SDK](https://vulkan.lunarg.com/sdk/home) naar `C:\VulkanSDK\1.4.363.0`. In VS Code bouw je met **Terminal > Run Build Task** (`Ctrl+Shift+B`) en kies je **Build Vrijstad**. Om direct te bouwen en te starten: **Ctrl+Shift+P** → **Tasks: Run Task** → **Build and Run Vrijstad**. Voor het bouwen sluit de taak een al draaiende Vrijstad netjes af, zodat Windows het uitvoerbestand niet blokkeert. Alleen een al gebouwde game starten kan met **Run Vrijstad**. Gebruik niet **C/C++ Compile Run: Compile** of de compile-knop van die extensie: die probeert één actief bestand te bouwen, terwijl dit project meerdere bronbestanden heeft. De executable komt in `output/vrijstad.exe`.

Starten of debuggen kan met **Run and Debug > Vrijstad** (`F5`). Deze configuratie bouwt alle bronbestanden eerst.

Om het spel met CMake Tools in VS Code te bouwen, installeer CMake en MSYS2 Make:

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-make
```

Kies in VS Code **Ctrl+Shift+P** → **CMake: Select Configure Preset** → **Windows (MSYS2 UCRT64)** en daarna **CMake: Select Build Preset** → **Build Vrijstad (Windows UCRT64)**. Gebruik vervolgens **CMake: Build**. De workspace wacht op een expliciete presetselectie, zodat CMake niet automatisch met een verkeerde Linux/WSL-kit configureert. De renderer vereist de Win32 Vulkan-surface.

## Besturing

- **W/S**: lopen of gas/rem
- **A/D**: draaien of sturen
- **Muis**: rondkijken; de cursor wordt tijdens het spelen verborgen en binnen het spelvenster gehouden
- **Shift**: rennen
- **E**: in een auto stappen of uitstappen
- **Spatie**: handrem in de auto
- **Esc**: afsluiten

De code is gesplitst op verantwoordelijkheid: `main.cpp` beheert venster en invoer, `Game.cpp` beheert wereld, simulatie en scene-geometrie, en `VulkanRenderer.cpp` beheert Vulkan. De renderer gebruikt Vulkan 1.4 met Win32-surface, swapchain en depth-buffer; Windows is daarom vereist.

De stad bevat zebrapaden, straatverlichting, gevarieerde bomen, bloemperken, vijvers, bankjes en gebogen wegverbindingen en wandelpaden. De auto's sturen geleidelijker en houden wat vaart mee bij het insturen. De hoek-HUD toont een stadsminimap met de gebogen routes, parken, voertuigen en richtingaanwijzer, plus voertuigsnelheid en loop-/rijstatus. De interface gebruikt een eigen openwereldstijl en kopieert geen specifieke game-HUD. De game probeert tot 120 FPS te draaien; de uiteindelijke snelheid hangt af van je computer.
