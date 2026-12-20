/******************************************************************************
 * $Id:  $
 *
 * Project:  OpenCPN
 * Purpose:  Ais Plugin
 * Author:   Johan van der Sman
 *
 ***************************************************************************
 * Frontend2  Author: Jon Gough  Version: 1.0.132
 ***************************************************************************
 *   Copyright (C) 2015 - 2020 Johan van der Sman                          *
 *   johan.sman@gmail.com                                                  *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the hope that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 *                                                                         *
 *   You should have received a copy of the GNU General Public License     *
 *   along with this program; if not, write to the                         *
 *   Free Software Foundation, Inc.,                                       *
 *   51 Franklin Street, Fifth Floor, Boston, MA 02110-1301,  USA.         *
 ***************************************************************************
 */
#include <wx/wxprec.h>

#ifndef  WX_PRECOMP
  #include <wx/wx.h>
#endif //precompiled headers

#include <wx/fileconf.h>
#include <wx/filename.h>
#include <wx/weakref.h>
#include <vector>
#include "aisradar_pi.h"

#ifdef __OCPN__ANDROID__
#include <QCoreApplication>
#include <QEvent>
#include <QPointer>
#include <QWidget>
#include <dlfcn.h>
#endif

#include "icons.h"				  

// the class factories, used to create and destroy instances of the PlugIn

extern "C" DECL_EXP opencpn_plugin* create_pi(void *ppimgr) {
#ifdef __OCPN__ANDROID__
    // The Android support archive supplies private static wx libraries. Their
    // stock lists (colours, pens, brushes, fonts) are not initialized by the
    // host's separate wxApp instance. Same as celestial_navigation_pi.
    if (!wxTheColourDatabase) wxInitializeStockLists();
#endif
    return new aisradar_pi(ppimgr);
}


extern "C" DECL_EXP void destroy_pi(opencpn_plugin* p) {
    delete p;
}


//---------------------------------------------------------------------------------------------------------
//
//    Ais PlugIn Implementation
//
//---------------------------------------------------------------------------------------------------------
#include "icons.h"


//---------------------------------------------------------------------------------------------------------
//
//          PlugIn initialization and de-init
//
//---------------------------------------------------------------------------------------------------------

#ifdef __OCPN__ANDROID__
// OpenCPN 5.14 copies the Plugins-list icon with pbm0->GetSubBitmap(), then
// unloads a disabled plugin (a new import starts disabled) and keeps the copy.
// GetSubBitmap() is virtual, so it runs in whichever wx built the wxBitmap
// object. On Android this plugin links its own static wx: a wxBitmap it built
// makes a copy whose data has a vtable inside this library, and the next
// Plugins list crashes in wxGDIObject::IsOk() once the library is unloaded.
// The host must therefore build the wxBitmap object itself, not only its
// image: m_panelBitmap is initialized directly from GetBitmapFromSVGFile(),
// which C++17 guarantees constructs it in place inside OpenCPN's libgorp.
// Assigning or copying into it would run this library's wx again.
// Same fix as celestial_navigation_pi 2.9.16.
static_assert(__cplusplus >= 201703L,
              "Android panel icon relies on C++17 guaranteed copy elision");

static wxBitmap HostBuiltPanelBitmap() {
    wxFileName svg;
    svg.SetPath(GetPluginDataDir("aisradar_pi"));
    svg.AppendDir("data");
    svg.SetFullName("aisradar_panel.svg");
    // OpenCPN rescales it to match the other icons. On Android the host
    // caches the render as icons/aisradar_panel.png and reuses it while the
    // size matches: 1.4.24-1.4.26 cached a 128x128 render of the SVG without
    // a viewBox (drawing stuck at 32 px in a corner), so use another size.
    return GetBitmapFromSVGFile(svg.GetFullPath(), 96, 96);
}
#endif

aisradar_pi::aisradar_pi(void *ppimgr)
: opencpn_plugin_118(ppimgr),
#ifdef __OCPN__ANDROID__
    m_panelBitmap(HostBuiltPanelBitmap()),
#endif
    m_pconfig(0),
    m_parent_window(0),
    m_pAisFrame(0),
    AisTargets(0),
    m_display_width(0),
    m_display_height(0),
    m_leftclick_tool_id(0),
    m_ais_frame_x(0),
    m_ais_frame_y(0),
    m_ais_frame_sx(0),
    m_ais_frame_sy(0),
    m_ais_range(0),
    m_lat(0.0),
    m_lon(0.0),
    m_cog(0.0),
    m_sog(0.0),
    m_sats(0),
    m_ais_show_icon(true),
    m_ais_use_ais(true),
    m_ais_north_up(false),
    m_pAisShowIcon(0),
    m_pAisUseAis(0)
{
    // On Android the plugin has its own static wx without image handlers
    if (!wxImage::FindHandler(wxBITMAP_TYPE_PNG)) {
        wxInitAllImageHandlers();
    }
    initialize_images();

	// Create the PlugIn icons  -from shipdriver
    // loads png file for the listing panel icon
    // Plugin Manager icon. OpenCPN rescales it to the font size and screen
    // density, so render the SVG large: shrinking stays sharp, enlarging
    // the 32x32 PNG would blur. The PNG is only a fallback.
#ifdef __OCPN__ANDROID__
    // m_panelBitmap was built by OpenCPN in the initializer list: never
    // assign to it here (see HostBuiltPanelBitmap).
    if (!m_panelBitmap.IsOk())
        wxLogWarning("AISradar Panel icon has NOT been loaded");
#else
    wxFileName fn;
    auto path = GetPluginDataDir("aisradar_pi");
    fn.SetPath(path);
    fn.AppendDir("data");
    fn.SetFullName("aisradar_panel.svg");
    if (fn.FileExists()) {
        m_panelBitmap = GetBitmapFromSVGFile(fn.GetFullPath(), 128, 128);
    }
    if (!m_panelBitmap.IsOk()) {
        fn.SetFullName("aisradar_panel.png");
        wxImage panelIcon(fn.GetFullPath());
        if (panelIcon.IsOk())
            m_panelBitmap = wxBitmap(panelIcon);
        else
            wxLogWarning("AISradar Panel icon has NOT been loaded");
    }
#endif
// End of from Shipdriver	


	
/*

    wxString shareLocn = GetPluginDataDir("aisradar_pi") + 
        _T("data") + wxFileName::GetPathSeparator();
    wxImage panelIcon(  shareLocn + _T("aisradar.png"));
	
  OLD METHOD - Don't use anymore
  initialize_images();
	wxString shareLocn = *GetpSharedDataLocation() +
        _T("plugins") + wxFileName::GetPathSeparator() +
        _T("aisradar_pi") + wxFileName::GetPathSeparator() +
        _T("data") + wxFileName::GetPathSeparator();
   wxImage panelIcon(  shareLocn + _T("aisradar.png"));
*/ 

/*  PRIVATE DATA DIRECTORY only when needed for user writable data, but do not use for ICONS!
    initialize_images();
	wxString shareLocn = *GetpPrivateApplicationDataLocation() + 
          _T("plugins") + wxFileName::GetPathSeparator() +
          _T("aisradar") + wxFileName::GetPathSeparator() +
          _T("data") + wxFileName::GetPathSeparator();
    wxImage panelIcon(  shareLocn + _T("aisradar.png"));
*/		

// SHOW THE TOOLBAR  BITMAP	IF SHOW ICON CHECKBOX IS CHECKED, DISPLAYS THE img_ais_pi bitmap
//   if(panelIcon.IsOk())
//        m_panelBitmap = wxBitmap(panelIcon); 
//    else
//        wxLogMessage(_T(" AISVIEW panel icon NOT loaded"));
//        m_panelBitmap = *_img_ais_pi;
}

aisradar_pi::~aisradar_pi() {
    if ( AisTargets ) {
        WX_CLEAR_ARRAY(*AisTargets);
        delete AisTargets;
        AisTargets=0;
    }
}


int aisradar_pi::Init(void) {
    AddLocaleCatalog( _T("opencpn-aisradar_pi") );
    m_ais_frame_x = m_ais_frame_y = 0;
    m_ais_frame_sx = m_ais_frame_sy = 200;
    m_pAisFrame = 0;
    m_lat= m_lon=0.;
    m_cog= m_sog=0.;
    m_sats=0;
    ::wxDisplaySize(&m_display_width, &m_display_height);
    m_pconfig = GetOCPNConfigObject();
    LoadConfig();
    if (AisTargets) {  // Init may be called more than once, check for cleanup
        WX_CLEAR_ARRAY(*AisTargets);
        delete AisTargets;
    }
    m_parent_window = GetOCPNCanvasWindow();

    if(m_ais_show_icon) {

      AddToolbarIcon();

   }

    AisTargets = GetAISTargetArray();
    return (WANTS_TOOLBAR_CALLBACK | INSTALLS_TOOLBAR_TOOL |
         WANTS_CONFIG | WANTS_AIS_SENTENCES  |
         WANTS_NMEA_EVENTS | WANTS_PLUGIN_MESSAGING | USES_AUI_MANAGER
    );
}
// Removed WANTS_PREFERENCES | before AIS

bool aisradar_pi::DeInit(void) {
#ifdef __OCPN__ANDROID__
    // wxWindow::Destroy delegates scheduling to the host wxApp, whose idle
    // queue may not run during Plugin Manager's modal import. Collect only
    // this private static wx library's windows (including an AIS window
    // already closed with Destroy() pending), and remove these exact objects
    // from either queue before releasing them synchronously before dlclose.
    // Same as celestial_navigation_pi 2.9.16.
    void* host = dlopen("libgorp.so", RTLD_NOW | RTLD_NOLOAD);
    auto* hostPending = host ? reinterpret_cast<wxList*>(dlsym(host, "wxPendingDelete")) : nullptr;
    if (host) dlclose(host);
    std::vector<wxWeakRef<wxWindow>> ownedWindows;
    std::vector<QPointer<QWidget>> ownedNativeWindows;
    for (auto node = wxTopLevelWindows.GetFirst(); node; node = node->GetNext()) {
        ownedWindows.emplace_back(node->GetData());
        ownedNativeWindows.emplace_back(node->GetData()->GetHandle());
    }
    auto removePending = [hostPending](wxWindow* window) {
        wxPendingDelete.DeleteObject(window);
        if (hostPending && hostPending != &wxPendingDelete)
            hostPending->DeleteObject(window);
    };
    for (auto& window : ownedWindows) if (window) removePending(window.get());
#endif

    if (m_pAisFrame) {
        // Do not go through Close(): its Destroy() is deferred, and the
        // window could then outlive this library. Delete it synchronously.
        AisFrame *frame = m_pAisFrame;
        frame->SaveState();
        m_pAisFrame = 0;
        frame->Hide();
        delete frame;
    }
    SaveConfig();

    if (m_leftclick_tool_id) {
        RemovePlugInTool(m_leftclick_tool_id);
        m_leftclick_tool_id = 0;
    }

#ifdef __OCPN__ANDROID__
    for (auto& window : ownedWindows) {
        if (!window) continue;
        removePending(window.get());
        delete window.get();
    }
    // The pinned wxQt defers native widget destruction even after the wx
    // wrapper is gone. A queued Qt event can then call a plugin vtable after
    // dlclose. Clear the wx handler properties and release these exact owned
    // native roots while plugin code is still mapped. QPointer makes an
    // entry already deleted with its parent harmless.
    for (auto& native : ownedNativeWindows) {
        if (!native) continue;
        const auto widgets = native->findChildren<QWidget*>();
        for (auto* widget : widgets) {
            wxWindow::QtStoreWindowPointer(widget, nullptr);
            widget->blockSignals(true);
        }
        wxWindow::QtStoreWindowPointer(native.data(), nullptr);
        native->blockSignals(true);
        delete native.data();
    }
    // Complete only already-scheduled Qt deletions while our vtables remain
    // mapped; do not pump input, timers, paint or worker callbacks.
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
#endif
    return true;
}


int aisradar_pi::GetAPIVersionMajor() {
    return OCPN_API_VERSION_MAJOR;
}


int aisradar_pi::GetAPIVersionMinor() {
    return OCPN_API_VERSION_MINOR;
}


int aisradar_pi::GetPlugInVersionMajor() {
    return PLUGIN_VERSION_MAJOR;
}


int aisradar_pi::GetPlugInVersionMinor() {
    return PLUGIN_VERSION_MINOR;
}

int aisradar_pi::GetPlugInVersionPatch() {
    return PLUGIN_VERSION_PATCH;
}

int aisradar_pi::GetPlugInVersionPost() {
    return PLUGIN_VERSION_TWEAK;
}

// Shipdriver uses the climatology_panel.png file to make the bitmap.
wxBitmap *aisradar_pi::GetPlugInBitmap()  { return &m_panelBitmap; }
// End of shipdriver process

wxString aisradar_pi::GetCommonName() {
   return _T(PLUGIN_COMMON_NAME);
}


wxString aisradar_pi::GetShortDescription() {
    return _(PLUGIN_SHORT_DESCRIPTION);
}


wxString aisradar_pi::GetLongDescription() {
    return _(PLUGIN_LONG_DESCRIPTION);
}


void aisradar_pi::SetDefaults(void) {
}


int aisradar_pi::GetToolbarToolCount(void) {
    return 1;
}


void aisradar_pi::ShowPreferencesDialog( wxWindow* parent ) {
    wxDialog *dialog = new wxDialog( parent, wxID_ANY, _("AIS view Preferences"), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE );
    int border_size = 4;

    wxColor     cl;
    GetGlobalColor(_T("DILG1"), &cl);
    dialog->SetBackgroundColour(cl);

    wxBoxSizer* PanelSizer = new wxBoxSizer(wxVERTICAL);
    dialog->SetSizer(PanelSizer);

    //  Ais toolbox icon checkbox
    wxStaticBox* AisBox = new wxStaticBox(dialog, wxID_ANY, _("Ais"));
    wxStaticBoxSizer* AisBoxSizer = new wxStaticBoxSizer(AisBox, wxVERTICAL);
    PanelSizer->Add(AisBoxSizer, 0, wxGROW|wxALL, border_size);

    m_pAisShowIcon = new wxCheckBox( dialog, -1, _("Show Ais icon:"), wxDefaultPosition, wxSize(-1, -1), 0 );
    AisBoxSizer->Add(m_pAisShowIcon, 1, wxALIGN_LEFT|wxALL, border_size);
    m_pAisShowIcon->SetValue(m_ais_show_icon);

    m_pAisUseAis = new wxCheckBox( dialog, -1, _("Use AIS as radar source:"), wxDefaultPosition, wxSize(-1, -1), 0 );
    AisBoxSizer->Add(m_pAisUseAis, 2, wxALIGN_LEFT|wxALL, border_size);
    m_pAisUseAis->SetValue(m_ais_use_ais);

    wxStdDialogButtonSizer* DialogButtonSizer = dialog->CreateStdDialogButtonSizer(wxOK|wxCANCEL);
    PanelSizer->Add(DialogButtonSizer, 0, wxALIGN_RIGHT|wxALL, 5);
    dialog->Fit();
    if(dialog->ShowModal() == wxID_OK)       {
         //    Show Icon changed value?
         if(m_ais_show_icon != m_pAisShowIcon->GetValue()) {
              m_ais_show_icon= m_pAisShowIcon->GetValue();
              if(m_ais_show_icon) {
                   AddToolbarIcon();
              } else {
                   RemovePlugInTool(m_leftclick_tool_id);
                   m_leftclick_tool_id = 0;
              }
         }
         m_ais_use_ais    = m_pAisUseAis->GetValue();
         SaveConfig();
    }

    delete dialog;
}


void aisradar_pi::AddToolbarIcon() {
    // FOR SVG ICONS  - CMakeLists.txt option PLUGIN_USE_SVG=ON
    // OpenCPN renders the SVGs at the toolbar size for the screen density
#ifdef PLUGIN_USE_SVG
    m_leftclick_tool_id = InsertPlugInToolSVG(_T( "AISradar" ),
        _svg_aisradar, _svg_aisradar_rollover, _svg_aisradar_toggled,
        wxITEM_CHECK, _("AISradar"), _T( "" ), NULL, AISVIEW_TOOL_POSITION, 0, this);
#else
    m_leftclick_tool_id  = InsertPlugInTool
        (_T(""), _img_ais_pi, _img_ais_pi, wxITEM_CHECK,
         _("AisView"), _T(""), NULL,
         AISVIEW_TOOL_POSITION, 0, this);
#endif
    // Keep the button in step with the window
    SetToolbarItemState(m_leftclick_tool_id, m_pAisFrame != 0);
}


void aisradar_pi::OnToolbarToolCallback(int id) {
    if(!m_pAisFrame) {
        m_pAisFrame = new AisFrame();
        m_pAisFrame->Create ( m_parent_window,
            this,
            -1,
            wxString::Format(_T("AISradar %d.%d"),
                PLUGIN_VERSION_MAJOR,
                PLUGIN_VERSION_MINOR
            ),
            wxPoint( m_ais_frame_x, m_ais_frame_y),
            wxSize( m_ais_frame_sx, m_ais_frame_sy)
        );
        m_pAisFrame->Show();
        if (m_leftclick_tool_id) SetToolbarItemState(m_leftclick_tool_id, true);
#ifdef __OCPN__ANDROID__
    } else if (!m_pAisFrame->IsShown()) {
        // Closed windows are only hidden on Android: show it again
        m_pAisFrame->Reopen();
        if (m_leftclick_tool_id) SetToolbarItemState(m_leftclick_tool_id, true);
#endif
    } else {
        m_pAisFrame->Close(true);
    }
}


void aisradar_pi::SetAISSentence(wxString &sentence) {
    // Ignore the AIS message itself. It is merely used as an event
    // to retrieve the AIS targets from the mainprogram
    // The targets are already updated to reflect the current message
    // So we re-use that information
    if (m_ais_use_ais) {
        GetAisTargets();
    }
    if ( m_pAisFrame ) {
        m_pAisFrame->Refresh();
    }
}


void aisradar_pi::SetPositionFix(PlugIn_Position_Fix &pfix) {
    // Check if our position changed
    // If so, update view otherwise not,
    if ( m_lat != pfix.Lat || m_lon != pfix.Lon || m_cog != pfix.Cog || m_sog != pfix.Sog ) {
        m_lat  = pfix.Lat;
        m_lon  = pfix.Lon;
        if (pfix.Cog>=0.0) {
            m_cog  = pfix.Cog;
        }
        if (pfix.Sog>=0.0) {
            m_sog  = pfix.Sog;
        }
        m_sats = pfix.nSats;
        if ( m_pAisFrame ) {
            m_pAisFrame->Refresh();
        }
    }
}


void aisradar_pi::SetPluginMessage(wxString &message_id, wxString &message_body) {
// Parse message with radar targets
// Format:
//    {
//        "RadarTargets" :
//        {
//            "Source"      : "BR24_pi",
//          "Orientation" : "North",
//            "TTL"         : 30,
//            "Targets" :
//            [
//                { "Brg" : 180, Range : 1.2 },
//                { "Brg" : 359, Range : 8.3 },
//                { "Brg" : 34, Range : 0.9 },
//                { "Brg" : 13, Range : 0.4 },
//                { "Brg" : 57, Range : 0.7 }
//            ]
//        }
//    }
//  TODO: implement parse routine
}


void aisradar_pi::OnAisFrameHidden() {
    // Android: the window was hidden, not destroyed; it is deleted in DeInit
    if (m_leftclick_tool_id) SetToolbarItemState(m_leftclick_tool_id, false);
    SaveConfig();
}


void aisradar_pi::OnAisFrameClose() {
    m_pAisFrame = 0;
    // Window closed by its own close box: release the toolbar button
    if (m_leftclick_tool_id) SetToolbarItemState(m_leftclick_tool_id, false);
    SaveConfig();
}


bool aisradar_pi::ShowMoored(void) {
    bool Result=true;
    m_pconfig->SetPath ( _T( "/Settings/AIS" ) );
    m_pconfig->Read ( _T( "bShowMooredTargets" ),  &Result, 1 );
    return Result;
}


double aisradar_pi::GetMooredSpeed(void) {
    double Result=0.;
    m_pconfig->SetPath ( _T( "/Settings/AIS" ) );
    m_pconfig->Read ( _T( "MooredTargetMaxSpeedKnots" ),  &Result, 0.0 );
    return Result;
}


bool aisradar_pi::ShowCogArrows(void) {
    bool Result=true;
    m_pconfig->SetPath ( _T( "/Settings/AIS" ) );
    m_pconfig->Read ( _T("bShowCOGArrows"), &Result, 1);
    return Result;
}


int aisradar_pi::GetCogArrowMinutes(void) {
    int Result=6;
    m_pconfig->SetPath ( _T( "/Settings/AIS" ) );
    m_pconfig->Read ( _T("CogArrowMinutes"), &Result, 6);
    return Result;
}


void aisradar_pi::SetColorScheme(PI_ColorScheme cs) {
    // Colours changed, pass the event on to the radarframe
    if ( m_pAisFrame ) {
        m_pAisFrame->SetColourScheme(cs);
        DimeWindow(m_pAisFrame);
    }
}


ArrayOfPlugIn_AIS_Targets  *aisradar_pi::GetAisTargets() {
    if ( AisTargets ) {
        WX_CLEAR_ARRAY(*AisTargets);
        delete AisTargets;
    }
    AisTargets = GetAISTargetArray();
    return AisTargets;
}


bool aisradar_pi::LoadConfig(void) {
    wxFileConfig *pConf = (wxFileConfig *)m_pconfig;
    if(pConf) {
        pConf->SetPath ( _T( "/Plugins/AISRadar" ) );
        pConf->Read ( _T( "ShowRADARIcon" ),  &m_ais_show_icon, 1 );
        pConf->Read ( _T( "UseAisRadar" ),  &m_ais_use_ais, 1 );
        pConf->Read ( _T( "NorthUp" ),  &m_ais_north_up, 0 );
        m_ais_frame_sx  = pConf->Read ( _T ( "RADARDialogSizeX" ),   300L );
        m_ais_frame_sy  = pConf->Read ( _T ( "RADARDialogSizeY" ),   300L );
        m_ais_frame_x   = pConf->Read ( _T ( "RADARDialogPosX" ),     50L );
        m_ais_frame_y   = pConf->Read ( _T ( "RADARDialogPosY" ),    170L );
        m_ais_range     = pConf->Read ( _T ( "RADARRange" ),           4L );
        return true;
    } else {
        return false;
    }
}


bool aisradar_pi::SaveConfig(void) {
    wxFileConfig *pConf = (wxFileConfig *)m_pconfig;
    if(pConf) {
        pConf->SetPath ( _T ( "/Plugins/AISRadar" ) );
        pConf->Write   ( _T ( "ShowRADARIcon" ),      m_ais_show_icon  );
        pConf->Write   ( _T ( "UseAisRadar" ),        m_ais_use_ais    );
        pConf->Write   ( _T ( "NorthUp" ),            m_ais_north_up   );
        pConf->Write   ( _T ( "RADARDialogSizeX" ),   m_ais_frame_sx   );
        pConf->Write   ( _T ( "RADARDialogSizeY" ),   m_ais_frame_sy   );
        pConf->Write   ( _T ( "RADARDialogPosX" ),    m_ais_frame_x    );
        pConf->Write   ( _T ( "RADARDialogPosY" ),    m_ais_frame_y    );
        pConf->Write   ( _T ( "RADARRange" ),         m_ais_range      );
        return true;
    } else {
        return false;
    }
}
