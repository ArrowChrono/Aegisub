param(
    [Parameter(Mandatory=$true)][long] $NativeWindowHandle,
    [Parameter(Mandatory=$true)][ValidateRange(1,2147483647)][int] $ExpectedProcessId,
    [Parameter(Mandatory=$true)][ValidateNotNullOrEmpty()][string] $DesktopName,
    [Parameter(Mandatory=$true)][string] $OutputPath,
    [ValidateNotNullOrEmpty()][string] $ExpectedWindowName='Preferences',
    [ValidateSet('Read','InspectButtonBounds','WaitForMenuEnabled','Invoke','ExpandMenu','InvokeMenu','Toggle','SetValue','Select','SelectRootTreeItem','AssertValue','AssertToggle','AssertEnabled')][string] $Action='Read',
    [string] $Name,
    [string] $Value,
    [string] $Label,
    [string] $Group
)
$ErrorActionPreference='Stop'
$clock=[Diagnostics.Stopwatch]::StartNew()
$result=[ordered]@{status='failed';native_window_handle=$NativeWindowHandle;expected_process_id=$ExpectedProcessId;expected_desktop_name=$DesktopName;expected_window_name=$ExpectedWindowName;action=$Action;name=$Name;value=$Value;label=$Label;group=$Group;observation=$null;error=$null}
$result.timings=[ordered]@{setup_ms=$null;observation_ms=$null;total_ms=$null}
try {
    if(-not ('IsolatedDesktopUia' -as [type])) {
        Add-Type -AssemblyName UIAutomationClient
        Add-Type -AssemblyName UIAutomationTypes
        Add-Type -AssemblyName WindowsBase
        $references=@([System.Windows.Automation.AutomationElement].Assembly.Location,[System.Windows.Automation.TreeScope].Assembly.Location,[System.Windows.Threading.Dispatcher].Assembly.Location)
        Add-Type -ReferencedAssemblies $references -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Runtime.ExceptionServices;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Automation;

public static class IsolatedDesktopUia {
    [DllImport("user32.dll", SetLastError=true)]
    static extern uint GetWindowThreadProcessId(IntPtr window, out uint processId);
    [DllImport("user32.dll", SetLastError=true)]
    static extern IntPtr GetThreadDesktop(uint threadId);
    [DllImport("kernel32.dll")]
    static extern uint GetCurrentThreadId();
    [DllImport("user32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern bool GetUserObjectInformationW(IntPtr handle, int index, IntPtr information, uint length, out uint needed);
    [DllImport("user32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern IntPtr OpenDesktopW(string name, uint flags, bool inherit, uint access);
    [DllImport("user32.dll", SetLastError=true)]
    static extern bool SetThreadDesktop(IntPtr desktop);
    [DllImport("user32.dll", SetLastError=true)]
    static extern bool CloseDesktop(IntPtr desktop);
    delegate bool EnumWindowProc(IntPtr window, IntPtr parameter);
    [DllImport("user32.dll", SetLastError=true)]
    static extern bool EnumDesktopWindows(IntPtr desktop, EnumWindowProc callback, IntPtr parameter);

    public sealed class ElementObservation {
        public string Name;
        public string ControlType;
        public string AutomationId;
        public bool Enabled;
        public long NativeWindowHandle;
        public bool Offscreen;
    }
    public sealed class Observation {
        public long NativeWindowHandle;
        public int ProcessId;
        public string AttachedDesktopName;
        public string Name;
        public string ControlType;
        public bool WindowPatternAvailable;
        public bool? IsModal;
        public int ButtonCount;
        public ElementObservation[] Descendants;
        public ActionObservation Action;
    }
    public sealed class ElementState {
        public string Name;
        public string ControlType;
        public double[] Bounds;
        public int[] RuntimeId;
        public bool Enabled;
        public bool ValuePatternAvailable;
        public string Value;
        public bool TogglePatternAvailable;
        public string ToggleState;
        public bool SelectionItemPatternAvailable;
        public bool? Selected;
        public bool InvokePatternAvailable;
        public bool ExpandCollapsePatternAvailable;
        public string ExpandCollapseState;
    }
    public sealed class ReadinessSample {
        public double ElapsedMilliseconds;
        public bool RootEnabled;
        public int MenuCount=-1;
        public int TargetCount=-1;
        public bool? TargetEnabled;
        public string NotReady;
        public string ExpansionError;
    }
    public sealed class ButtonBoundsObservation {
        public string Name;
        public double[] Bounds;
    }
    public sealed class ActionObservation {
        public string Action;
        public string TargetName;
        public string TargetControlType;
        public int[] RuntimeId;
        public string Label;
        public string Group;
        public string ParentName;
        public string ParentControlType;
        public int[] ParentRuntimeId;
        public int[] SelectionTreeRuntimeId;
        public ElementState Before;
        public ElementState After;
        public ElementState ParentAfter;
        public ElementState[] Targets;
        public ButtonBoundsObservation[] ButtonCandidates;
        public ReadinessSample[] ReadinessSamples;
        public bool Completed;
    }
    public static Observation LastObservation;
    static ElementState State(AutomationElement element) {
        AutomationElement.AutomationElementInformation current = element.Current;
        ElementState state = new ElementState { Name=current.Name, ControlType=current.ControlType.ProgrammaticName, Enabled=current.IsEnabled };
        object pattern;
        state.ValuePatternAvailable = element.TryGetCurrentPattern(ValuePattern.Pattern, out pattern);
        if (state.ValuePatternAvailable) state.Value=((ValuePattern)pattern).Current.Value;
        state.TogglePatternAvailable = element.TryGetCurrentPattern(TogglePattern.Pattern, out pattern);
        if (state.TogglePatternAvailable) state.ToggleState=((TogglePattern)pattern).Current.ToggleState.ToString();
        state.SelectionItemPatternAvailable = element.TryGetCurrentPattern(SelectionItemPattern.Pattern, out pattern);
        if (state.SelectionItemPatternAvailable) state.Selected=((SelectionItemPattern)pattern).Current.IsSelected;
        state.InvokePatternAvailable = element.TryGetCurrentPattern(InvokePattern.Pattern, out pattern);
        state.ExpandCollapsePatternAvailable = element.TryGetCurrentPattern(ExpandCollapsePattern.Pattern, out pattern);
        if (state.ExpandCollapsePatternAvailable) state.ExpandCollapseState=((ExpandCollapsePattern)pattern).Current.ExpandCollapseState.ToString();
        return state;
    }
    static AutomationElement Unique(AutomationElement root, ControlType type, string name, TreeScope search=TreeScope.Descendants) {
        if (String.IsNullOrEmpty(name)) throw new ArgumentException("A nonempty accessible target name is required");
        Condition condition = new AndCondition(new PropertyCondition(AutomationElement.ControlTypeProperty, type), new PropertyCondition(AutomationElement.NameProperty, name));
        AutomationElementCollection matches = root.FindAll(search, condition);
        if (matches.Count != 1) throw new InvalidOperationException("Expected exactly one " + type.ProgrammaticName + " named '" + name + "'; actual count=" + matches.Count);
        return matches[0];
    }
    static AutomationElement RootTreeItem(AutomationElement root, string name, out AutomationElement tree) {
        AutomationElementCollection trees=root.FindAll(TreeScope.Descendants, new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.Tree));
        if (trees.Count != 1) throw new InvalidOperationException("Expected exactly one owned navigation Tree; actual count=" + trees.Count);
        tree=trees[0];
        AutomationElement target=Unique(tree, ControlType.TreeItem, name, TreeScope.Children);
        AutomationElement parent=TreeWalker.ControlViewWalker.GetParent(target);
        if (parent == null || !Automation.Compare(parent.GetRuntimeId(), tree.GetRuntimeId()))
            throw new InvalidOperationException("The named root TreeItem is not a direct control-view child of the unique navigation Tree");
        return target;
    }
    static AutomationElement LabeledEdit(AutomationElement root, string label) {
        AutomationElement caption = Unique(root, ControlType.Text, label);
        AutomationElement sibling = TreeWalker.ControlViewWalker.GetNextSibling(caption);
        if (sibling == null) throw new InvalidOperationException("The accessible label has no following control-view sibling");
        List<AutomationElement> edits = new List<AutomationElement>();
        if (sibling.Current.ControlType == ControlType.Edit) edits.Add(sibling);
        AutomationElementCollection descendants = sibling.FindAll(TreeScope.Descendants, new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.Edit));
        foreach (AutomationElement edit in descendants) edits.Add(edit);
        if (edits.Count != 1) throw new InvalidOperationException("The accessible label's following sibling must own exactly one edit; actual count=" + edits.Count);
        return edits[0];
    }
    static object RequiredPattern(AutomationElement target, AutomationPattern pattern) {
        object value;
        if (!target.TryGetCurrentPattern(pattern, out value)) throw new InvalidOperationException("Target does not expose " + pattern.ProgrammaticName);
        return value;
    }
    static AutomationElementCollection NamedMenuItems(AutomationElement scope, string name) {
        if (String.IsNullOrEmpty(name)) throw new ArgumentException("A nonempty accessible menu name is required");
        return scope.FindAll(TreeScope.Descendants, new AndCondition(new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.MenuItem), new PropertyCondition(AutomationElement.NameProperty, name)));
    }
    static void WaitForMenuEnabled(AutomationElement root, Observation observation, string name, string label) {
        ActionObservation operation=new ActionObservation { Action="WaitForMenuEnabled", TargetName=name, Label=label };
        observation.Action=operation;
        List<ReadinessSample> samples=new List<ReadinessSample>();
        System.Diagnostics.Stopwatch deadline=System.Diagnostics.Stopwatch.StartNew();
        while (deadline.ElapsedMilliseconds < 3500) {
            ReadinessSample sample=new ReadinessSample { ElapsedMilliseconds=deadline.Elapsed.TotalMilliseconds, RootEnabled=root.Current.IsEnabled };
            samples.Add(sample);
            operation.ReadinessSamples=samples.ToArray();
            if (!sample.RootEnabled) sample.NotReady="root-disabled";
            else {
                AutomationElementCollection menus=NamedMenuItems(root,label);
                sample.MenuCount=menus.Count;
                if (menus.Count > 1) throw new InvalidOperationException("Initialization menu is not unique");
                if (menus.Count == 0) sample.NotReady="menu-missing";
                else {
                    AutomationElement menu=menus[0];
                    if (!menu.Current.IsEnabled) sample.NotReady="menu-disabled";
                    else {
                        ExpandCollapsePattern expansion=(ExpandCollapsePattern)RequiredPattern(menu,ExpandCollapsePattern.Pattern);
                        bool expanded=true;
                        if (expansion.Current.ExpandCollapseState == ExpandCollapseState.Collapsed) {
                            try { expansion.Expand(); }
                            catch (ElementNotEnabledException error) {
                                sample.NotReady="menu-expand-disabled";
                                sample.ExpansionError=error.ToString();
                                expanded=false;
                            }
                        }
                        if (expanded) {
                            if (expansion.Current.ExpandCollapseState != ExpandCollapseState.Expanded) throw new InvalidOperationException("Initialization menu did not expand");
                            AutomationElementCollection targets=NamedMenuItems(menu,name);
                            sample.TargetCount=targets.Count;
                            if (targets.Count > 1) throw new InvalidOperationException("Initialization menu item is not unique");
                            if (targets.Count == 0) sample.NotReady="item-missing";
                            else {
                                AutomationElement target=targets[0];
                                sample.TargetEnabled=target.Current.IsEnabled;
                                if (!sample.TargetEnabled.Value) sample.NotReady="item-disabled";
                                else {
                                    operation.TargetControlType=target.Current.ControlType.ProgrammaticName;
                                    operation.RuntimeId=target.GetRuntimeId();
                                    operation.ParentName=menu.Current.Name;
                                    operation.ParentControlType=menu.Current.ControlType.ProgrammaticName;
                                    operation.ParentRuntimeId=menu.GetRuntimeId();
                                    operation.Before=State(target);
                                    operation.After=State(target);
                                    expansion.Collapse();
                                    operation.ParentAfter=State(menu);
                                    if (operation.ParentAfter.ExpandCollapseState != "Collapsed") throw new InvalidOperationException("Initialization menu did not collapse");
                                    if (!root.Current.IsEnabled) sample.NotReady="root-disabled-after-collapse";
                                    else { operation.Completed=true; return; }
                                }
                            }
                        }
                    }
                }
            }
            Thread.Sleep(25);
        }
        throw new TimeoutException("The initialized enabled application menu item was not observed within 3.5 seconds");
    }
    static void Perform(AutomationElement root, Observation observation, string action, string name, string value, string label, string group) {
        if (action == "Read") return;
        if (action == "InspectButtonBounds") {
            ActionObservation inspection=new ActionObservation { Action=action };
            observation.Action=inspection;
            if (String.IsNullOrEmpty(value)) throw new ArgumentException("Button inspection requires screen rectangles");
            AutomationElementCollection buttons=root.FindAll(TreeScope.Descendants, new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.Button));
            List<ElementState> targets=new List<ElementState>();
            foreach (string rectangle in value.Split(';')) {
                string[] coordinates=rectangle.Split(',');
                if (coordinates.Length != 4) throw new ArgumentException("Button screen rectangles require four coordinates");
                int[] expected=new int[4];
                for (int i=0; i<4; ++i) expected[i]=Int32.Parse(coordinates[i], System.Globalization.CultureInfo.InvariantCulture);
                if (expected[2] <= expected[0] || expected[3] <= expected[1]) throw new ArgumentException("Button screen rectangle must be nonempty");
                AutomationElement matchedButton=null;
                int matches=0;
                foreach (AutomationElement button in buttons) {
                    System.Windows.Rect actual=button.Current.BoundingRectangle;
                    if (actual.Left == expected[0] && actual.Top == expected[1] && actual.Right == expected[2] && actual.Bottom == expected[3]) {
                        matchedButton=button;
                        ++matches;
                    }
                }
                if (matches != 1) {
                    List<ButtonBoundsObservation> candidates=new List<ButtonBoundsObservation>();
                    foreach (AutomationElement candidate in buttons) {
                        AutomationElement.AutomationElementInformation information=candidate.Current;
                        System.Windows.Rect candidateBounds=information.BoundingRectangle;
                        candidates.Add(new ButtonBoundsObservation { Name=information.Name, Bounds=new double[] { candidateBounds.Left, candidateBounds.Top, candidateBounds.Right, candidateBounds.Bottom } });
                    }
                    inspection.ButtonCandidates=candidates.ToArray();
                    throw new InvalidOperationException("Expected exactly one button at screen rectangle " + rectangle + "; actual count=" + matches);
                }
                ElementState state=State(matchedButton);
                System.Windows.Rect bounds=matchedButton.Current.BoundingRectangle;
                state.Bounds=new double[] { bounds.Left, bounds.Top, bounds.Right, bounds.Bottom };
                state.RuntimeId=matchedButton.GetRuntimeId();
                targets.Add(state);
                inspection.Targets=targets.ToArray();
            }
            inspection.Completed=true;
            return;
        }
        if (action == "WaitForMenuEnabled") { WaitForMenuEnabled(root,observation,name,label); return; }
        AutomationElement scope = String.IsNullOrEmpty(group) ? root : Unique(root, ControlType.Group, group);
        AutomationElement target;
        AutomationElement selectionTree=null;
        if (action == "SetValue" || action == "AssertValue") target=LabeledEdit(scope, label);
        else if (action == "Toggle" || action == "AssertToggle") target=Unique(scope, ControlType.CheckBox, name);
        else if (action == "Select") target=Unique(scope, ControlType.TreeItem, name);
        else if (action == "SelectRootTreeItem") target=RootTreeItem(scope, name, out selectionTree);
        else if (action == "ExpandMenu") target=Unique(scope, ControlType.MenuItem, name);
        else if (action == "InvokeMenu") target=Unique(Unique(scope, ControlType.MenuItem, label), ControlType.MenuItem, name);
        else target=Unique(scope, ControlType.Button, name);
        ElementState before = State(target);
        ActionObservation operation = new ActionObservation { Action=action, TargetName=before.Name, TargetControlType=before.ControlType, RuntimeId=target.GetRuntimeId(), Label=label, Group=group, Before=before };
        if (selectionTree != null) {
            AutomationElement parent=TreeWalker.ControlViewWalker.GetParent(target);
            operation.ParentName=parent.Current.Name;
            operation.ParentControlType=parent.Current.ControlType.ProgrammaticName;
            operation.ParentRuntimeId=parent.GetRuntimeId();
            operation.SelectionTreeRuntimeId=selectionTree.GetRuntimeId();
        }
        observation.Action=operation;
        if (action == "AssertValue") {
            ValuePattern pattern=(ValuePattern)RequiredPattern(target, ValuePattern.Pattern);
            if (!String.Equals(pattern.Current.Value, value, StringComparison.Ordinal)) throw new InvalidOperationException("Actual UIA edit value differs from the literal expected value");
        } else if (action == "AssertToggle") {
            if (value != "On" && value != "Off") throw new ArgumentException("AssertToggle requires On or Off");
            TogglePattern pattern=(TogglePattern)RequiredPattern(target, TogglePattern.Pattern);
            if (pattern.Current.ToggleState.ToString() != value) throw new InvalidOperationException("Actual UIA toggle state differs from the expected state");
        } else if (action == "AssertEnabled") {
            if (value != "True" && value != "False") throw new ArgumentException("AssertEnabled requires True or False");
            if (before.Enabled != (value == "True")) throw new InvalidOperationException("Actual UIA enabled state differs from the expected state");
        } else {
            if (!before.Enabled) throw new InvalidOperationException("The accessible action target is disabled");
            if (action == "Invoke" || action == "InvokeMenu") ((InvokePattern)RequiredPattern(target, InvokePattern.Pattern)).Invoke();
            else if (action == "ExpandMenu") {
                ExpandCollapsePattern pattern=(ExpandCollapsePattern)RequiredPattern(target, ExpandCollapsePattern.Pattern);
                if (pattern.Current.ExpandCollapseState != ExpandCollapseState.Collapsed) throw new InvalidOperationException("The application menu must start collapsed");
                pattern.Expand();
                if (pattern.Current.ExpandCollapseState != ExpandCollapseState.Expanded) throw new InvalidOperationException("The application menu did not expand");
            }
            else if (action == "Toggle") ((TogglePattern)RequiredPattern(target, TogglePattern.Pattern)).Toggle();
            else if (action == "Select" || action == "SelectRootTreeItem") ((SelectionItemPattern)RequiredPattern(target, SelectionItemPattern.Pattern)).Select();
            else if (action == "SetValue") {
                ValuePattern pattern=(ValuePattern)RequiredPattern(target, ValuePattern.Pattern);
                if (pattern.Current.IsReadOnly) throw new InvalidOperationException("The accessible edit is read-only");
                pattern.SetValue(value);
            } else throw new ArgumentException("Unsupported UIA action");
        }
        operation.Completed=true;
        if (action != "Invoke" && action != "InvokeMenu") operation.After=State(target);
    }
    static string DesktopName(uint threadId) {
        IntPtr borrowed = GetThreadDesktop(threadId);
        if (borrowed == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error(), "GetThreadDesktop failed");
        uint needed;
        bool initial = GetUserObjectInformationW(borrowed, 2, IntPtr.Zero, 0, out needed);
        int error = Marshal.GetLastWin32Error();
        if (initial || error != 122 || needed < 2)
            throw new Win32Exception(error, "Desktop name size query did not report the required Unicode buffer");
        IntPtr buffer = Marshal.AllocHGlobal(checked((int)needed));
        try {
            if (!GetUserObjectInformationW(borrowed, 2, buffer, needed, out needed))
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Reading target desktop name failed");
            string name = Marshal.PtrToStringUni(buffer);
            if (String.IsNullOrEmpty(name)) throw new InvalidOperationException("Target desktop name is empty");
            return name;
        } finally { Marshal.FreeHGlobal(buffer); }
    }
    public static Observation Read(long nativeWindowHandle, int expectedProcessId, string expectedDesktopName, string expectedWindowName, string action, string name, string value, string label, string group) {
        LastObservation=null;
        IntPtr window = new IntPtr(nativeWindowHandle);
        IntPtr desktop = OpenDesktopW(expectedDesktopName, 0, false, 0xff);
        if (desktop == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error(), "Opening target desktop failed");
        Observation observation = null;
        Exception failure = null;
        Thread worker = new Thread(delegate() {
            try {
                if (!SetThreadDesktop(desktop)) throw new Win32Exception(Marshal.GetLastWin32Error(), "Attaching UIA thread to target desktop failed");
                uint processId;
                uint threadId = GetWindowThreadProcessId(window, out processId);
                if (threadId == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "Reading target window membership failed");
                if (processId != (uint)expectedProcessId) throw new InvalidOperationException("Target HWND belongs to a different process");
                int matches = 0;
                EnumWindowProc callback = delegate(IntPtr candidate, IntPtr parameter) {
                    if (candidate == window) ++matches;
                    return true;
                };
                if (!EnumDesktopWindows(desktop, callback, IntPtr.Zero))
                    throw new Win32Exception(Marshal.GetLastWin32Error(), "Enumerating owned desktop windows failed");
                GC.KeepAlive(callback);
                if (matches != 1) throw new InvalidOperationException("Target HWND is not a unique member of the owned desktop");
                string desktopName = DesktopName(GetCurrentThreadId());
                if (!String.Equals(desktopName, expectedDesktopName, StringComparison.Ordinal))
                    throw new InvalidOperationException("UIA client thread did not attach to the owned desktop");
                AutomationElement root = AutomationElement.FromHandle(window);
                AutomationElement.AutomationElementInformation current = root.Current;
                if (current.NativeWindowHandle != unchecked((int)nativeWindowHandle) || current.ProcessId != expectedProcessId || current.Name != expectedWindowName)
                    throw new InvalidOperationException("UIA root identity differs from the owned window HWND, PID or expected name");
                List<ElementObservation> descendants = new List<ElementObservation>();
                int buttons = 0;
                AutomationElementCollection elements = root.FindAll(TreeScope.Descendants, Condition.TrueCondition);
                foreach (AutomationElement element in elements) {
                    AutomationElement.AutomationElementInformation item = element.Current;
                    if (item.ControlType == ControlType.Button) ++buttons;
                    descendants.Add(new ElementObservation { Name=item.Name, ControlType=item.ControlType.ProgrammaticName, AutomationId=item.AutomationId, Enabled=item.IsEnabled, NativeWindowHandle=item.NativeWindowHandle, Offscreen=item.IsOffscreen });
                }
                object pattern;
                bool hasWindowPattern = root.TryGetCurrentPattern(WindowPattern.Pattern, out pattern);
                observation = new Observation {
                    NativeWindowHandle=nativeWindowHandle, ProcessId=current.ProcessId, AttachedDesktopName=desktopName,
                    Name=current.Name, ControlType=current.ControlType.ProgrammaticName, ButtonCount=buttons,
                    WindowPatternAvailable=hasWindowPattern, IsModal=hasWindowPattern ? (bool?)((WindowPattern)pattern).Current.IsModal : null,
                    Descendants=descendants.ToArray()
                };
                LastObservation=observation;
                if (buttons <= 0) throw new InvalidOperationException("The owned UIA tree did not expose a real button element");
                Perform(root, observation, action, name, value, label, group);
            } catch (Exception error) { failure=error; }
        });
        try {
            worker.SetApartmentState(ApartmentState.MTA);
            worker.IsBackground=true;
            worker.Start();
            if (!worker.Join(5000)) throw new TimeoutException("Attached desktop UIA observation exceeded five seconds");
            if (failure != null) ExceptionDispatchInfo.Capture(failure).Throw();
            return observation;
        } finally {
            if (!worker.IsAlive && !CloseDesktop(desktop))
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Closing owned target desktop handle failed");
        }
    }
}
'@
    }
    $result.timings.setup_ms=$clock.Elapsed.TotalMilliseconds
    $result.observation=[IsolatedDesktopUia]::Read($NativeWindowHandle,$ExpectedProcessId,$DesktopName,$ExpectedWindowName,$Action,$Name,$Value,$Label,$Group)
    if($null -eq $result.observation) {throw 'The owned UIA tree observation is missing.'}
    $result.status='passed'
} catch {
    if($null -eq $result.observation -and ('IsolatedDesktopUia' -as [type])) {$result.observation=[IsolatedDesktopUia]::LastObservation}
    $result.error=$_.Exception.ToString()
    throw
} finally {
    $result.timings.total_ms=$clock.Elapsed.TotalMilliseconds
    if($null -ne $result.timings.setup_ms) {$result.timings.observation_ms=$result.timings.total_ms-$result.timings.setup_ms}
    $result | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath $OutputPath -Encoding UTF8
}
