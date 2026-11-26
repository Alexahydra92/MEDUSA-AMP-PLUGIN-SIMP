#pragma once

#include <JuceHeader.h>

// Where the user told MEDUSA to find its Resources (IR / Presets / Images).
// Saved in  %APPDATA%\MEDUSA\resources_path.txt  (per user, survives updates).
namespace MedusaPaths
{
    inline juce::File configFile()
    {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                   .getChildFile("MEDUSA").getChildFile("resources_path.txt");
    }

    inline juce::File getSavedRoot()
    {
        const auto text = configFile().loadFileAsString().trim();
        const juce::File f(text);
        return (text.isNotEmpty() && f.isDirectory()) ? f : juce::File();
    }

    inline void setSavedRoot(const juce::File& folder)
    {
        const auto cfg = configFile();
        cfg.getParentDirectory().createDirectory();
        cfg.replaceWithText(folder.getFullPathName());
    }

    // Folders the picked directory may stand for:
    //  the Resources folder itself, a folder inside it, or its parent.
    inline juce::Array<juce::File> savedBases()
    {
        juce::Array<juce::File> bases;
        const auto root = getSavedRoot();

        if (root != juce::File())
        {
            bases.add(root);
            bases.add(root.getChildFile("Resources"));
            bases.add(root.getParentDirectory());
        }

        return bases;
    }
}
