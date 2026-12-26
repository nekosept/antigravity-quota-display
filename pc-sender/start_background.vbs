Set WshShell = CreateObject("WScript.Shell")
Set fso = CreateObject("Scripting.FileSystemObject")
dir = fso.GetParentFolderName(WScript.ScriptFullName)

pyw = ""
versions = Array("Python314", "Python313", "Python312", "Python311")
For Each v In versions
    candidate = WshShell.ExpandEnvironmentStrings("%LOCALAPPDATA%\Programs\Python\" & v & "\pythonw.exe")
    If fso.FileExists(candidate) Then
        pyw = """" & candidate & """"
        Exit For
    End If
Next
If pyw = "" Then
    pyw = "pyw -3"
End If

WshShell.CurrentDirectory = dir
WshShell.Run pyw & " """ & dir & "\sender.py"" --port auto --interval 15", 0, False
