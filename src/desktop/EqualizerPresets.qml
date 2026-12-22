import QtQml

QtObject {
    readonly property var choices: [
        { key: "flat", name: qsTr("Flat"), description: qsTr("Leave the sound unchanged.") },
        { key: "bass", name: qsTr("Bass boost"), description: qsTr("Give drums and bass more weight.") },
        { key: "vocal", name: qsTr("Vocal clarity"), description: qsTr("Help voices stand out over music.") },
        { key: "night", name: qsTr("Night mode"), description: qsTr("Lift quiet dialogue and soften loud effects.") },
        { key: "custom", name: qsTr("Custom"), description: qsTr("Adjust five bands from bass to treble.") }
    ]
}
