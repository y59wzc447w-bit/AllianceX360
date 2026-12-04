# Third-party notices

## Xbox 360 kernel and XAM export ordinal names

The files `src/xbox_export_tables.hpp` contain Xbox 360 export names and ordinal
numbers derived from the following Xenia source files:

- `src/xenia/kernel/xboxkrnl/xboxkrnl_table.inc`
- `src/xenia/kernel/xam/xam_table.inc`

Upstream project: https://github.com/xenia-project/xenia  
Pinned revision: 95a5c3ee250f80c3b9d139658649d9ffb6db3eec  
Copyright (c) 2013-2021 Ben Vanik. All rights reserved.  
License: BSD 3-Clause.

The AllianceX360 project uses only the ordinal/name data. It does not link to,
embed, or invoke the Xenia emulator runtime. No export in this database is
considered callable merely because its name is known; all entries remain
unimplemented until a native AllianceX360 service is explicitly registered.

Copyright (c) 2015, Ben Vanik.
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.
    * Neither the name of the project nor the
      names of its contributors may be used to endorse or promote products
      derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL BEN VANIK BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

