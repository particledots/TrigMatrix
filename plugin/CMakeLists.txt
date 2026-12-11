# The TrigMatrix plugin wrapper: what Logic sees (an AU MIDI effect, type aumi), the controls and the panel.
# The pattern logic and note handling live in ../engine.
#
# The identifiers below were chosen once, for the first build, and must never change
# (Logic finds saved projects' plugins by them).

juce_add_plugin(TrigMatrix
    COMPANY_NAME                "particledots"
    BUNDLE_ID                   com.particledots.trigmatrix
    PLUGIN_MANUFACTURER_CODE    Pdot
    PLUGIN_CODE                 TrMx
    FORMATS                     AU VST3
    PRODUCT_NAME                "TrigMatrix"
    PLUGIN_NAME                 "TrigMatrix"
    DESCRIPTION                 "Topographic drum sequencer MIDI effect (GPL-3.0; not affiliated with Mutable Instruments)"
    IS_SYNTH                    FALSE
    IS_MIDI_EFFECT              TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           TRUE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Fx
    AU_MAIN_TYPE                kAudioUnitType_MIDIProcessor
)

target_sources(TrigMatrix PRIVATE
    Source/Parameters.h
    Source/Parameters.cpp
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
    Source/Controls.h
    Source/Controls.cpp
    Source/Style.h
)

target_compile_definitions(TrigMatrix PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(TrigMatrix
    PRIVATE
        trigmatrix_engine
        TrigMatrixFonts
        juce::juce_audio_processors
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)
