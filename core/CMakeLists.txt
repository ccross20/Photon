cmake_minimum_required(VERSION 3.5)

project(photon-core VERSION 0.1 LANGUAGES CXX)

set(CMAKE_INCLUDE_CURRENT_DIR ON)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(QT NAMES Qt6 COMPONENTS Widgets Network)
find_package(Qt${QT_VERSION_MAJOR} COMPONENTS Widgets Network)
find_package(Qt6 REQUIRED COMPONENTS Gui GuiPrivate)  # QRhi (rhi/qrhi.h) for the canvas system
find_package(Qt6 REQUIRED COMPONENTS ShaderTools)     # qt6_add_shaders for canvas node shaders
find_package(Qt6 REQUIRED COMPONENTS Quick Qml QuickWidgets)
find_package(Qt6 REQUIRED COMPONENTS
    MultimediaWidgets
)
find_package(Qt6 REQUIRED COMPONENTS Concurrent)
find_package(Qt6 REQUIRED COMPONENTS Sql)             # SongLibrary's SQLite catalog
find_package(Qt6 REQUIRED COMPONENTS Core)
find_package(Qt6 REQUIRED COMPONENTS Core)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(Qt6 REQUIRED COMPONENTS Core)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(Qt6 REQUIRED COMPONENTS Core)
find_package(Qt6 REQUIRED COMPONENTS Core)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(Qt6 REQUIRED COMPONENTS Core)

set(PROJECT_SOURCES
        photon-global.h
        audio/audioprocessor.h
        audio/audioprocessor.cpp
        audio/songdata.h
        audio/songdata.cpp
        audio/songanalysis.h
        audio/songanalysis.cpp
        audio/stemplayer.h
        audio/stemplayer.cpp
        audio/levelanalysisprocess.h
        audio/levelanalysisprocess.cpp
        audio/virtualdjcaptureprocess.h
        audio/virtualdjcaptureprocess.cpp
        parametereditor.h
        parametereditor.cpp
        channel/parameter/boolchannelparameter.h
        channel/parameter/boolchannelparameter.cpp
        channel/parameter/channelparameter.h
        channel/parameter/channelparameter.cpp
        channel/parameter/colorchannelparameter.h
        channel/parameter/colorchannelparameter.cpp
        channel/parameter/numberchannelparameter.h
        channel/parameter/numberchannelparameter.cpp
        channel/parameter/optionchannelparameter.h
        channel/parameter/optionchannelparameter.cpp
        channel/parameter/point2channelparameter.h
        channel/parameter/point2channelparameter.cpp
        channel/parameter/view/boolchannelparameterview.h
        channel/parameter/view/boolchannelparameterview.cpp
        channel/parameter/view/channelparameterview.h
        channel/parameter/view/channelparameterview.cpp
        channel/parameter/view/colorchannelparameterview.h
        channel/parameter/view/colorchannelparameterview.cpp
        channel/parameter/view/numberchannelparameterview.h
        channel/parameter/view/numberchannelparameterview.cpp
        channel/parameter/view/optionchannelparameterview.h
        channel/parameter/view/optionchannelparameterview.cpp
        channel/parameter/view/point2channelparameterview.h
        channel/parameter/view/point2channelparameterview.cpp
        channel/parameter/view/channelparameterwidget.h
        channel/parameter/view/channelparameterwidget.cpp
        data/dmxmatrix.h
        data/dmxmatrix.cpp
        data/types.h
        fixture/dmxreceiver.h
        fixture/fixture.h
        fixture/fixture.cpp
        fixture/fixturechannel.h
        fixture/fixturechannel_p.h
        fixture/fixturechannel.cpp
        fixture/fixturecollection.h
        fixture/fixturecollection.cpp
        fixture/fixturelibrary.h
        fixture/fixturelibrary.cpp
        fixture/fixturequery.h
        fixture/fixturequery.cpp
        fixture/fixturegroup.h
        fixture/fixturegroup.cpp
        fixture/fixturegroupeditor.h
        fixture/fixturegroupeditor.cpp
        scene/scenezone.h
        scene/scenezone.cpp
        fixture/fixtureeditorwidget.h
        fixture/fixtureeditorwidget.cpp
        fixture/colorcalibrationdialog.h
        fixture/colorcalibrationdialog.cpp
        fixture/fixturemask.h
        fixture/fixturemask.cpp
        fixture/fixturevirtualchannel.h
        fixture/fixturevirtualchannel.cpp
        fixture/fixturewheel.h
        fixture/fixturewheel.cpp
        fixture/capability/anglecapability.h
        fixture/capability/anglecapability.cpp
        fixture/capability/colorcapability.h
        fixture/capability/colorcapability.cpp
        fixture/capability/colorintensitycapability.h
        fixture/capability/colorintensitycapability.cpp
        fixture/capability/fixturecolorcalibration.h
        fixture/capability/fixturecolorcalibration.cpp
        fixture/capability/dimmercapability.h
        fixture/capability/dimmercapability.cpp
        fixture/capability/ctocapability.h
        fixture/capability/ctocapability.cpp
        fixture/capability/uvcapability.h
        fixture/capability/uvcapability.cpp
        fixture/capability/fixturecapability.h
        fixture/capability/fixturecapability.cpp
        fixture/capability/nofunctioncapability.h
        fixture/capability/nofunctioncapability.cpp
        fixture/capability/shutterstrobecapability.h
        fixture/capability/shutterstrobecapability.cpp
        fixture/capability/wheelslotcapability.h
        fixture/capability/wheelslotcapability.cpp
        graph/bus/busevaluator.h
        graph/bus/busevaluator.cpp
        graph/bus/busgraph.h
        graph/bus/busgraph.cpp
        graph/bus/dmxgeneratematrixnode.h
        graph/bus/dmxgeneratematrixnode.cpp
        graph/bus/dmxwriternode.h
        graph/bus/dmxwriternode.cpp
        graph/bus/dmxsubgraphnode.h
        graph/bus/dmxsubgraphnode.cpp
        graph/bus/outputoverridesnode.h
        graph/bus/outputoverridesnode.cpp
        graph/bus/sequencenode.h
        graph/bus/sequencenode.cpp
        graph/node/math/arithmeticnode.h
        graph/node/math/arithmeticnode.cpp
        graph/node/math/delaynode.h
        graph/node/math/delaynode.cpp
        graph/node/math/trigonometrynode.h
        graph/node/math/trigonometrynode.cpp
        graph/node/math/pointcomposenode.h
        graph/node/math/pointcomposenode.cpp
        graph/node/math/pointdecomposenode.h
        graph/node/math/pointdecomposenode.cpp
        graph/node/math/point3dcomposenode.h
        graph/node/math/point3dcomposenode.cpp
        graph/node/math/point3ddecomposenode.h
        graph/node/math/point3ddecomposenode.cpp
        graph/node/math/roundnode.h
        graph/node/math/roundnode.cpp
        graph/node/math/mathconstantnode.h
        graph/node/math/mathconstantnode.cpp
        graph/node/math/absolutenode.h
        graph/node/math/absolutenode.cpp
        graph/node/math/invertnode.h
        graph/node/math/invertnode.cpp
        graph/node/math/easeddelaynode.h
        graph/node/math/easeddelaynode.cpp
        graph/node/math/squarerootnode.h
        graph/node/math/squarerootnode.cpp
        graph/node/math/mathfunctionnode.h
        graph/node/math/mathfunctionnode.cpp
        graph/node/math/clampnode.h
        graph/node/math/clampnode.cpp
        graph/node/math/powernode.h
        graph/node/math/powernode.cpp
        graph/node/math/minmaxnode.h
        graph/node/math/minmaxnode.cpp
        graph/node/math/logarithmnode.h
        graph/node/math/logarithmnode.cpp
        graph/parameter/canvasparameter.h
        graph/parameter/canvasparameter.cpp
        graph/parameter/colorparameter.h
        graph/parameter/colorparameter.cpp
        graph/parameter/tagsparameter.h
        graph/parameter/tagsparameter.cpp
        graph/parameter/dmxmatrixparameter.h
        graph/parameter/dmxmatrixparameter.cpp
        graph/parameter/fixtureparameter.h
        graph/parameter/fixtureparameter.cpp
        graph/parameter/pathparameter.h
        graph/parameter/pathparameter.cpp
        graph/parameter/vector3dparameter.h
        graph/parameter/vector3dparameter.cpp
        graph/parameter/matrixparameter.h
        graph/parameter/matrixparameter.cpp
        gui/dialog/settingsdialog.h
        gui/dialog/settingsdialog.cpp
        gui/dialog/appsettingspage.h
        gui/dialog/appsettingspage.cpp
        gui/dialog/generalsettingspage.h
        gui/dialog/generalsettingspage.cpp
        gui/dialog/fixturelibrarydialog.h
        gui/dialog/fixturelibrarydialog.cpp
        gui/dialog/startupdialog.h
        gui/dialog/startupdialog.cpp
        gui/dmxviewer/dmxviewer.h
        gui/dmxviewer/dmxviewer.cpp
        gui/dmxviewer/dmxviewercells.h
        gui/dmxviewer/dmxviewercells.cpp
        gui/dmxpatch/dmxpatchgrid.h
        gui/dmxpatch/dmxpatchgrid.cpp
        gui/guimanager.h
        gui/guimanager_p.h
        gui/guimanager.cpp
        gui/waveformwidget.h
        gui/waveformwidget.cpp
        gui/dialog/songanalysisdialog.h
        gui/dialog/songanalysisdialog.cpp
        gui/songannotator/notationstyle.h
        gui/songannotator/songannotationview.h
        gui/songannotator/songannotationview.cpp
        gui/songannotator/songannotatorwindow.h
        gui/songannotator/songannotatorwindow.cpp
        gui/color/colorpalettewidget.h
        gui/color/colorpalettewidget.cpp
        gui/menufactory.h
        gui/menufactory.cpp
        gui/panel.h
        gui/panel_p.h
        gui/panel.cpp
        gui/panel/buspanel.h
        gui/panel/buspanel.cpp
        gui/panel/projectpanel.h
        gui/panel/projectpanel_p.h
        gui/panel/projectpanel.cpp
        gui/panel/dmxviewerpanel.h
        gui/panel/dmxviewerpanel.cpp
        gui/panel/dmxpatchpanel.h
        gui/panel/dmxpatchpanel_p.h
        gui/panel/dmxpatchpanel.cpp
        gui/properties/propertyaddress.h
        gui/properties/propertyaddress.cpp
        gui/properties/propertysubject.h
        gui/properties/propertysubject.cpp
        gui/properties/propertycontroller.h
        gui/properties/propertycontroller.cpp
        gui/properties/propertyaddressbar.h
        gui/properties/propertyaddressbar.cpp
        gui/properties/propertytabbar.h
        gui/properties/propertytabbar.cpp
        gui/properties/gizmopropertyeditor.h
        gui/properties/gizmopropertyeditor.cpp
        gui/panel/propertiespanel.h
        gui/panel/propertiespanel_p.h
        gui/panel/propertiespanel.cpp
        gui/panel/songlibrarypanel.h
        gui/panel/songlibrarypanel_p.h
        gui/panel/songlibrarypanel.cpp
        library/songlibrary.h
        library/songlibrary.cpp
        gui/panel/routineeditpanel.h
        gui/panel/routineeditpanel.cpp
        gui/panel/sequencepanel.h
        gui/panel/sequencepanel.cpp
        gui/pixellayout/pixellayoutpanel.h
        gui/pixellayout/pixellayoutpanel.cpp
        gui/pixellayout/pixellayouteditorwidget.h
        gui/pixellayout/pixellayouteditorwidget.cpp
        gui/pixellayout/pixellayoutcanvas.h
        gui/pixellayout/pixellayoutcanvas.cpp
        pixel/pixellayoutedit.h
        pixel/pixellayoutedit.cpp
        gui/window.h
        gui/window.cpp
        photoncore.h
        photoncore.cpp
        project/project.h
        project/project.cpp
        project/projectresource.h
        project/projectresource.cpp
        project/projectmodel.h
        project/projectmodel.cpp
        project/projecticons.h
        project/projecticons.cpp
        color/colorresource.h
        color/colorresource.cpp
        color/colorcollection.h
        color/colorcollection.cpp
        color/gradientresource.h
        color/gradientresource.cpp
        color/gradientcollection.h
        color/gradientcollection.cpp
        color/colorpaletteresource.h
        color/colorpaletteresource.cpp
        color/colorpalettecollection.h
        color/colorpalettecollection.cpp
        routine/node/fixturewriternode.h
        routine/node/fixturewriternode.cpp
        routine/node/globalsnode.h
        routine/node/globalsnode.cpp
        routine/node/numberinputnode.h
        routine/node/numberinputnode.cpp
        routine/node/colorinputnode.h
        routine/node/colorinputnode.cpp
        routine/node/booleaninputnode.h
        routine/node/booleaninputnode.cpp
        routine/node/integerinputnode.h
        routine/node/integerinputnode.cpp
        routine/node/stringinputnode.h
        routine/node/stringinputnode.cpp
        routine/node/colorpaletteinputnode.h
        routine/node/colorpaletteinputnode.cpp
        routine/node/fixtureinfonode.h
        routine/node/fixtureinfonode.cpp
        routine/routineevaluationcontext.h
        routine/routine.h
        routine/routine.cpp
        routine/routinecollection.h
        routine/routinecollection.cpp
        plugin/iplugin.h
        pixel/canvas.h
        pixel/canvas.cpp
        pixel/pixellayout.h
        pixel/pixellayout.cpp
        pixel/pixellayoutcollection.h
        pixel/pixellayoutcollection.cpp
        pixel/pixelsource.h
        pixel/pixelsource.cpp
        pixel/pixelarrange.h
        pixel/pixelarrange.cpp
        pixel/pixelsourcelayout.h
        pixel/pixelsourcelayout.cpp
        pixel/pixelstrip.h
        pixel/pixelstrip.cpp
        plugin/pluginfactory.h
        plugin/pluginfactory.cpp
        scene/sceneiterator.h
        scene/scenemanager.h
        scene/scenemanager.cpp
        scene/scenemodel.h
        scene/scenemodel.cpp
        scene/scenegroup.h
        scene/scenegroup.cpp
        scene/scenefactory.h
        scene/scenefactory.cpp
        scene/sceneobject.h
        scene/sceneobject_p.h
        scene/sceneobject.cpp
        scene/truss.h
        scene/truss.cpp
        scene/scenesurface.h
        scene/scenesurface.cpp
        sequence/cuelayer.h
        sequence/cuelayer.cpp
        sequence/channel.h
        sequence/channel_p.h
        sequence/channel.cpp
        sequence/channeleffect.h
        sequence/channeleffect_p.h
        sequence/channeleffect.cpp
        sequence/clip.h
        sequence/clip_p.h
        sequence/clip.cpp
        sequence/cliplayer.h
        sequence/cliplayer_p.h
        sequence/cliplayer.cpp
        sequence/constantchanneleffect.h
        sequence/constantchanneleffect.cpp
        sequence/fixtureclip.h
        sequence/fixtureclip.cpp
        sequence/gradientchanneleffect.h
        sequence/gradientchanneleffect.cpp
        sequence/layer.h
        sequence/layer_p.h
        sequence/layer.cpp
        sequence/routineclip.h
        sequence/routineclip.cpp
        sequence/sequence.h
        sequence/sequence_p.h
        sequence/sequence.cpp
        sequence/sequencecollection.h
        sequence/sequencecollection.cpp
        sequence/track.h
        sequence/track.cpp
        sequence/viewer/clipmodel.h
        sequence/viewer/clipmodel.cpp
        sequence/viewer/sequenceclip.h
        sequence/viewer/sequenceclip.cpp
        sequence/viewer/channeleffecteditor.h
        sequence/viewer/channeleffecteditor_p.h
        sequence/viewer/channeleffecteditor.cpp
        sequence/viewer/clipstructureviewer.h
        sequence/viewer/clipstructureviewer.cpp
        sequence/viewer/clipeffecteditor.h
        sequence/viewer/clipeffecteditor.cpp
        sequence/viewer/layeritem.h
        sequence/viewer/layeritem.cpp
        sequence/viewer/stackedparameterwidget.h
        sequence/viewer/stackedparameterwidget.cpp
        sequence/viewer/timebar.h
        sequence/viewer/timebar.cpp
        sequence/viewer/timelineheader.h
        sequence/viewer/timelineheader.cpp
        sequence/viewer/timelinecliplayer.h
        sequence/viewer/timelinecliplayer.cpp
        sequence/viewer/timelinescene.h
        sequence/viewer/timelinescene.cpp
        sequence/viewer/timelineviewer.h
        sequence/viewer/timelineviewer.cpp
        sequence/viewer/sequencewaveformeditor.h
        sequence/viewer/sequencewaveformeditor.cpp
        sequence/viewer/sequencewidget.h
        sequence/viewer/sequencewidget.cpp
        sequence/viewer/waveformheader.h
        sequence/viewer/waveformheader_p.h
        sequence/viewer/waveformheader.cpp
        settings/resourcemanager.h
        settings/resourcemanager.cpp
        settings/settings.h
        settings/settings.cpp
        settings/settingspage.h
        settings/settingspage.cpp
        settings/applicationsettings.h
        settings/applicationsettings.cpp
        state/colorstate.h
        state/colorstate.cpp
        state/colorwheelstate.h
        state/colorwheelstate.cpp
        state/dimmerstate.h
        state/dimmerstate.cpp
        state/ctostate.h
        state/ctostate.cpp
        state/uvstate.h
        state/uvstate.cpp
        state/focusstate.h
        state/focusstate.cpp
        state/panstate.h
        state/panstate.cpp
        state/stateevaluationcontext.h
        state/shutterstate.h
        state/shutterstate.cpp
        state/state.h
        state/state.cpp
        state/statecapability.h
        state/statecapability.cpp
        state/tiltstate.h
        state/tiltstate.cpp
        state/zoomstate.h
        state/zoomstate.cpp
        third-party/advanced-docking/ads_globals.cpp
        third-party/advanced-docking/DockAreaTabBar.cpp
        third-party/advanced-docking/DockAreaTitleBar.cpp
        third-party/advanced-docking/DockAreaWidget.cpp
        third-party/advanced-docking/DockComponentsFactory.cpp
        third-party/advanced-docking/DockContainerWidget.cpp
        third-party/advanced-docking/DockFocusController.cpp
        third-party/advanced-docking/DockingStateReader.cpp
        third-party/advanced-docking/DockManager.cpp
        third-party/advanced-docking/DockOverlay.cpp
        third-party/advanced-docking/DockSplitter.cpp
        third-party/advanced-docking/DockWidget.cpp
        third-party/advanced-docking/DockWidgetTab.cpp
        third-party/advanced-docking/ElidingLabel.cpp
        third-party/advanced-docking/FloatingDockContainer.cpp
        third-party/advanced-docking/FloatingDragPreview.cpp
        third-party/advanced-docking/IconProvider.cpp
        third-party/advanced-docking/AutoHideSideBar.cpp
        third-party/advanced-docking/AutoHideTab.cpp
        third-party/advanced-docking/AutoHideDockContainer.cpp
        third-party/advanced-docking/PushButton.cpp
        third-party/advanced-docking/ResizeHandle.cpp
        third-party/advanced-docking/linux/FloatingWidgetTitleBar.cpp
        third-party/fastnoise.h
        third-party/fastnoise.cpp
        timekeeper.h
        timekeeper.cpp
        util/noisegenerator.h
        util/noisegenerator.cpp
        util/utils.h
        util/utils.cpp
        util/gradient.h
        util/gradient.cpp
        graph/parameter/gradientparameter.h
        graph/parameter/gradientparameter.cpp
        gui/color/gradientwidget.h
        gui/color/gradientwidget.cpp
        resources.qrc
)

qt_add_resources(PROJECT_SOURCES third-party/advanced-docking/ads.qrc)

add_library(photon-core SHARED ${PROJECT_SOURCES}
    gui/resourceeditorwidget.h gui/resourceeditorwidget.cpp
    scene/scenearrow.h scene/scenearrow.cpp
    scene/scenehelperobject.h scene/scenehelperobject.cpp
    scene/scenedirection.h scene/scenedirection.cpp
    scene/sceneaxis.h scene/sceneaxis.cpp
    scene/sceneboundaryrectangle.h scene/sceneboundaryrectangle.cpp
    scene/sceneboundaryoval.h scene/sceneboundaryoval.cpp
    scene/scenepointmarker.h scene/scenepointmarker.cpp
    scene/scenefalloff.h scene/scenefalloff.cpp
    scene/sceneduplicate.h scene/sceneduplicate.cpp
    scene/scenebox.h scene/scenebox.cpp
    scene/sceneambientlight.h scene/sceneambientlight.cpp
    scene/scenedirectionallight.h scene/scenedirectionallight.cpp
    midi/midioutput.h midi/midioutput.cpp
    state/gobostate.h state/gobostate.cpp
    fixture/capability/wheelshakecapability.h fixture/capability/wheelshakecapability.cpp
    fixture/capability/wheelrotationcapability.h fixture/capability/wheelrotationcapability.cpp
    fixture/capability/wheelslotrotationcapability.h fixture/capability/wheelslotrotationcapability.cpp
    state/wheelrotationstate.h state/wheelrotationstate.cpp
    state/wheelslotrotationstate.h state/wheelslotrotationstate.cpp
    state/lensrotationstate.h state/lensrotationstate.cpp
    state/prismstate.h state/prismstate.cpp
    data/spline.cpp data/spline.h
    util/BezierUtils.h
    util/mathutils.h
    channel/splinechanneleffect.h channel/splinechanneleffect.cpp
    channel/parameter/channelparametercontainer.h channel/parameter/channelparametercontainer.cpp
    channel/parameter/fileparameter.h channel/parameter/fileparameter.cpp
    channel/parameter/view/filechannelparameterview.h channel/parameter/view/filechannelparameterview.cpp
    graph/parameter/textureparameter.h graph/parameter/textureparameter.cpp
    routine/node/baseroutinenode.h routine/node/baseroutinenode.cpp
    graph/parameter/point2dparameter.h graph/parameter/point2dparameter.cpp
    routine/node/pointinputnode.h routine/node/pointinputnode.cpp
    pixel/fixturepixellayout.h pixel/fixturepixellayout.cpp
    pixel/fixturepixelsource.h pixel/fixturepixelsource.cpp
    graph/bus/surfacenode.h graph/bus/surfacenode.cpp
    surface/surface.h surface/surface.cpp
    processcontext.h
    surface/surface_p.h
    surface/surfacegizmo.h surface/surfacegizmo.cpp
    surface/gizmoproperty.h surface/gizmoproperty.cpp
    surface/containergizmo.h surface/containergizmo.cpp
    surface/viewer/surfacequickview.h surface/viewer/surfacequickview.cpp
    surface/surfacegizmo_p.h
    surfaceqml.qrc
    surface/viewer/surfacewidget.h surface/viewer/surfacewidget.cpp
    gui/panel/surfacepanel.h gui/panel/surfacepanel.cpp
    surface/surfacecollection.h surface/surfacecollection.cpp
    surface/buttongizmo.h surface/buttongizmo.cpp
    surface/togglegizmo.h surface/togglegizmo.cpp
    surface/dialgizmo.h surface/dialgizmo.cpp
    surface/xypadgizmo.h surface/xypadgizmo.cpp
    surface/huegizmo.h surface/huegizmo.cpp
    surface/segmentedgizmo.h surface/segmentedgizmo.cpp
    surface/surfacegizmocontainer.h surface/surfacegizmocontainer.cpp
    surface/surfacegraph.h surface/surfacegraph.cpp
    graph/bus/dmxreadernode.h graph/bus/dmxreadernode.cpp
    graph/node/writedmxchannelnode.h graph/node/writedmxchannelnode.cpp
    graph/node/switchnode.h graph/node/switchnode.cpp
    graph/node/fixture/fixturetreeselection.h graph/node/fixture/fixturetreeselection.cpp
    graph/node/fixture/allfixturesnode.h graph/node/fixture/allfixturesnode.cpp
    graph/node/fixture/selectfixturesnode.h graph/node/fixture/selectfixturesnode.cpp
    graph/node/fixture/fixturegroupnode.h graph/node/fixture/fixturegroupnode.cpp
    graph/node/library/savedcolornode.h graph/node/library/savedcolornode.cpp
    graph/node/library/savedgradientnode.h graph/node/library/savedgradientnode.cpp
    graph/node/library/savedpalettenode.h graph/node/library/savedpalettenode.cpp
    graph/node/library/savedresourcedrop.h graph/node/library/savedresourcedrop.cpp
    graph/node/scene/sceneobjectinfonode.h graph/node/scene/sceneobjectinfonode.cpp
    graph/node/scene/matrixdecomposenode.h graph/node/scene/matrixdecomposenode.cpp
    data/commonmodel.h data/commonmodel.cpp
    surface/gizmofactory.h surface/gizmofactory.cpp
    surface/palettegizmo.h surface/palettegizmo.cpp
    resources/fixtures/betopper-bee-eye.json resources/fixtures/betopper-lb150.json resources/fixtures/betopper-LPC1818.json resources/fixtures/both-lighting-ir-4.json resources/fixtures/Chauvet-Pyxis.json resources/fixtures/proteus-hybrid.json resources/fixtures/shehds-jws-web.json resources/fixtures/shehds-led-18x18.json
    graph/node/gizmo/buttongizmonode.h graph/node/gizmo/buttongizmonode.cpp
    graph/node/fixture/fixturesubgraphnode.h graph/node/fixture/fixturesubgraphnode.cpp
    graph/parameter/fixturelistparameter.h graph/parameter/fixturelistparameter.cpp
    graph/node/graphcontextnode.h graph/node/graphcontextnode.cpp
    resources/fixtures/martin-mac-quantum.json
    surface/slidergizmo.h surface/slidergizmo.cpp
    graph/node/gizmo/slidergizmonode.h graph/node/gizmo/slidergizmonode.cpp
    graph/node/gizmo/gizmovaluenode.h graph/node/gizmo/gizmovaluenode.cpp
    graph/node/fixture/fixturestatenode.h graph/node/fixture/fixturestatenode.cpp
    surface/viewer/fixturestateeditor.h surface/viewer/fixturestateeditor.cpp
    fixture/capability/prismrotationcapability.h fixture/capability/prismrotationcapability.cpp
    fixture/capability/prismcapability.h fixture/capability/prismcapability.cpp
    graph/parameter/colorpaletteparameter.h graph/parameter/colorpaletteparameter.cpp
    graph/node/pixel/pixelgraph.h graph/node/pixel/pixelgraph.cpp
    graph/node/pixel/pixelsfromstripsnode.h graph/node/pixel/pixelsfromstripsnode.cpp
    graph/node/pixel/pixelsfromlayoutgroupnode.h graph/node/pixel/pixelsfromlayoutgroupnode.cpp
    graph/parameter/pixellistparameter.h graph/parameter/pixellistparameter.cpp
    virtualdj/virtualdjconnector.h virtualdj/virtualdjconnector.cpp
    resources/fixtures/elation-dartz-360.json
    resources/fixtures/bee-eye.json
    rhi/rhicontext.h rhi/rhicontext.cpp
    rhi/rhibackend.h rhi/rhibackend.cpp
    graph/parameter/rhitextureparameter.h graph/parameter/rhitextureparameter.cpp
    graph/parameter/pixellayoutlistparameter.h graph/parameter/pixellayoutlistparameter.cpp
    graph/node/canvas/canvasoutputnode.h graph/node/canvas/canvasoutputnode.cpp
    graph/node/canvas/canvasrenderable.h
    graph/node/canvas/canvassubgraphnode.h graph/node/canvas/canvassubgraphnode.cpp
    graph/node/canvas/canvasrendermanager.h graph/node/canvas/canvasrendermanager.cpp
    graph/node/canvas/basecanvasnode.h graph/node/canvas/basecanvasnode.cpp
    graph/node/canvas/canvasfillnode.h graph/node/canvas/canvasfillnode.cpp
    graph/node/canvas/canvastransformnode.h graph/node/canvas/canvastransformnode.cpp
    graph/node/canvas/canvasnoisenode.h graph/node/canvas/canvasnoisenode.cpp
    graph/node/canvas/canvaslevelsnode.h graph/node/canvas/canvaslevelsnode.cpp
    graph/node/canvas/canvascompositenode.h graph/node/canvas/canvascompositenode.cpp
    graph/node/canvas/canvasshapenode.h graph/node/canvas/canvasshapenode.cpp
    graph/node/canvas/canvastilenode.h graph/node/canvas/canvastilenode.cpp
    graph/node/canvas/canvasoffsetnode.h graph/node/canvas/canvasoffsetnode.cpp
    graph/node/canvas/canvasmasknode.h graph/node/canvas/canvasmasknode.cpp
    graph/node/canvas/canvaswipenode.h graph/node/canvas/canvaswipenode.cpp
    graph/node/canvas/canvasgradientnode.h graph/node/canvas/canvasgradientnode.cpp
    graph/node/canvas/canvasgradientmapnode.h graph/node/canvas/canvasgradientmapnode.cpp
    graph/node/canvas/palettetogradientnode.h graph/node/canvas/palettetogradientnode.cpp
    graph/node/canvas/gradientreversenode.h graph/node/canvas/gradientreversenode.cpp
    graph/node/canvas/gradientremapnode.h graph/node/canvas/gradientremapnode.cpp
    graph/node/canvas/gradientsamplenode.h graph/node/canvas/gradientsamplenode.cpp
    graph/node/canvas/gradientmixnode.h graph/node/canvas/gradientmixnode.cpp
    graph/node/canvas/canvasdmxsampler.h graph/node/canvas/canvasdmxsampler.cpp
    gui/panel/canvaspreviewwindow.h gui/panel/canvaspreviewwindow.cpp
    gui/panel/canvaspreviewpanel.h gui/panel/canvaspreviewpanel.cpp
    fixture/capability/lasercapability.h fixture/capability/lasercapability.cpp
    virtualdj/virtualdjplayback.h virtualdj/virtualdjplayback.cpp
    graph/bus/virtualdjplayernode.h graph/bus/virtualdjplayernode.cpp
    sequence/viewer/clippropertyeditor.h sequence/viewer/clippropertyeditor.cpp
    sequence/clipclipboard.h sequence/clipclipboard.cpp
    fixture/lasersetupdialog.h fixture/lasersetupdialog.cpp
    fixture/lasercontentbrowser.h fixture/lasercontentbrowser.cpp
    state/laserstates.h state/laserstates.cpp
    graph/node/fixture/laserstatenode.h graph/node/fixture/laserstatenode.cpp
    resources/fixtures/pangolin-fb4.json
    resources/fixtures/generic-fog-machine.json
    resources/fixtures/pangolin-quickshow.json
    fixture/capability/fogcapability.h fixture/capability/fogcapability.cpp
    state/fogstate.h state/fogstate.cpp)

qt6_add_shaders(photon-core "canvas_shaders"
    PREFIX "/canvas/shaders"
    BASE "rhi/shaders"
    FILES
        rhi/shaders/fullscreen.vert
        rhi/shaders/fill.frag
        rhi/shaders/transform.frag
        rhi/shaders/blit.frag
        rhi/shaders/gather.vert
        rhi/shaders/gather.frag
        rhi/shaders/noise.frag
        rhi/shaders/levels.frag
        rhi/shaders/composite.frag
        rhi/shaders/shape.frag
        rhi/shaders/tile.frag
        rhi/shaders/offset.frag
        rhi/shaders/mask.frag
        rhi/shaders/wipe.frag
        rhi/shaders/gradient.frag
        rhi/shaders/gradientmap.frag
)

target_include_directories(photon-core PUBLIC ../core)
target_include_directories(photon-core PUBLIC ../keira)
target_include_directories(photon-core PUBLIC third-party/advanced-docking)

target_link_libraries(photon-core PUBLIC photon-ui)
target_link_libraries(photon-core PRIVATE keira)
target_link_libraries(photon-core PRIVATE Qt6::Concurrent)
target_link_libraries(photon-core PRIVATE Qt6::Sql)
if(APPLE)
    # MidiOutput
    target_link_libraries(photon-core PRIVATE "-framework CoreMIDI" "-framework CoreFoundation")
endif()
target_link_libraries(photon-core PRIVATE Qt6::Quick Qt6::Qml Qt6::QuickWidgets)

target_link_libraries(photon-core PRIVATE Qt${QT_VERSION_MAJOR}::Widgets)
target_link_libraries(photon-core PRIVATE
    Qt6::MultimediaWidgets
    Qt6::Network
    Qt6::GuiPrivate
)
target_link_libraries(photon-core PRIVATE Qt6::Core)
target_link_libraries(photon-core PRIVATE Qt6::Core)
target_link_libraries(photon-core PRIVATE Qt6::Widgets)
target_link_libraries(photon-core PRIVATE Qt6::Core)
target_link_libraries(photon-core PRIVATE Qt6::Widgets)
target_link_libraries(photon-core PRIVATE Qt6::Widgets)
target_link_libraries(photon-core PRIVATE Qt6::Widgets)
target_link_libraries(photon-core PRIVATE Qt6::Core)
target_link_libraries(photon-core PRIVATE Qt6::Core)
target_link_libraries(photon-core PRIVATE Qt6::Widgets)
target_link_libraries(photon-core PRIVATE Qt6::Widgets)
target_link_libraries(photon-core PRIVATE Qt6::Widgets)
target_link_libraries(photon-core PRIVATE Qt6::Widgets)
target_link_libraries(photon-core PRIVATE Qt6::Widgets)
target_link_libraries(photon-core PRIVATE Qt6::Widgets)
target_link_libraries(photon-core PRIVATE Qt6::Widgets)
target_link_libraries(photon-core PRIVATE Qt6::Widgets)
target_link_libraries(photon-core PRIVATE Qt6::Core)

target_compile_definitions(photon-core PRIVATE PHOTONCORE_LIBRARY)
# Default location of the Python song-analysis tool (tools/song-analysis), used
# until one is set in Settings > General.
target_compile_definitions(photon-core PRIVATE PHOTON_SONG_ANALYSIS_DIR="${PROJECT_SOURCE_DIR}/../tools/song-analysis")

add_custom_command(TARGET photon-core POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/resources/fixtures" "${PROJECT_BINARY_DIR}/../photon-desktop/fixtures/"
)
