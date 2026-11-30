# Copyright (C) 2026, Sorbonne Universite, LIP6
# This file is part of the VerifMSI++ project, under the GPL v3.0 license
# See https://www.gnu.org/licenses/gpl-3.0.en.html for license information
# SPDX-License-Identifier: GPL-3.0-only
# Author(s): Lucie Chauvière, Quentin L. Meunier

import sys
import os



class Gadget:

    def __init__(self, nbShares = 3, order = 2, prop = 'ni', withGlitches = False, noFalsePositive = False, benchmark = None, outfile = None, currentScript = None, bitwidth = 1, multMode = False, withAdditionalRand = False, outputTarget = 'terminal', article = None, descriptionGenerator = None, descriptionFile = None, verbose = False):
        self.nbShares = nbShares
        self.order = order
        self.prop = prop
        self.withGlitches = withGlitches
        self.noFalsePositive = noFalsePositive
        self.benchmark = benchmark
        self.outfile = outfile
        self.currentScript = currentScript
        self.multMode = multMode
        self.bitwidth = bitwidth
        self.withAdditionalRand = withAdditionalRand    # only used for isw_and
        self.outputTarget = outputTarget
        self.article = article
        self.descriptionGenerator = descriptionGenerator
        self.descriptionFile = descriptionFile
        self.verbose = verbose


    def usage(self):
        print('Usage: %s [options]' % self.currentScript)
        print('%s' % self.descriptionGenerator)
        print('Options:')
        print('-f,   --outfile <file>         : Set the name of the generated output file to <file> (default: %s_gen_<n>_shares)' % self.benchmark)
        print('-n,   --nb-shares <n>          : Set the number of shares in the scheme to <n> (default: %d)' % self.nbShares)
        print('-o,   --order <o>              : Set the order of the verification to <o> (default: <n> - 1)')
        print('-bw,  --bitwidth <bw>          : Set the bitwidth of the inputs to <bw> (default: %d)' % self.bitwidth)
        print('-p,   --prop <p>               : Set security property to verify to <p>: either \'ni\' (Non-Interference), \'sni\' (Strong Non-Interference), \'rni\' (Relaxed Non-Interference), \'pini\' (Probe-Isolating Non-Interference), \'opini\' (Output-PINI) or \'tps\' (Treshold Probing Security). NI, SNI, RNI, PINI and OPINI use a share description for the inputs, while TPS uses a secrets + masks description (default: %s)' % self.prop)
        print('-m,   --mult-mode              : Use multiplication gadget instead of and (defaut: %s)' % (self.multMode and 'Yes' or 'No'))
        print('-nm,  --without-mult-mode      : Do not use multiplication gadget (defaut: %s)' % (self.multMode and 'No' or 'Yes'))
        print('-g,   --with-glitches          : Consider glitch propagation throughout gates (defaut: %s)' % (self.withGlitches and 'Yes' or 'No'))
        print('-ng,  --without-glitches       : Do not consider glitch propagation throughout gates (defaut: %s)' % (self.withGlitches and 'No' or 'Yes'))
        print('-fp,  --with-false-positive    : Perform symbolic verification only, can lead to false positive (defaut: %s)' % (self.noFalsePositive and 'No' or 'Yes'))
        print('-nfp, --without-false-positive : Perform symbolic verification, then enumerate if symbolic verification failed (defaut: %s)' % (self.noFalsePositive and 'Yes' or 'No'))
        print('-v,   --verbose                : Display more details about the computation (defaut: %s)' % (self.verbose and 'Yes' or 'No'))
        print('-nv,  --no-verbose             : Display less details about the computation (defaut: %s)' % (self.verbose and 'No' or 'Yes'))
        print('-t,   --output-target <f>      : Display the output in the terminal (\'terminal\') or in the file <f> (default: %s)' % self.outputTarget)
        if (self.benchmark == 'isw_and' or self.benchmark == 'isw_and_refresh'):
            print('-r,   --with-rand              : Use an additional random for computing expressions of the form a_i & b_j (default: %s),' % (self.withAdditionalRand and 'Yes' or 'No'))
            print('-nr,  --without-rand           : Do not use additional random for computing expressions of the form a_i & b_j (default: %s)' % (self.withAdditionalRand and 'No' or 'Yes'))
        print('')
        print('%s' % self.article)

    #@staticmethod
    def propPy2cpp(self):
        if self.prop == 'tps':
            return 'TPS'
        elif self.prop == 'ni':
            return 'NI'
        elif self.prop == 'sni':
            return 'SNI'
        elif self.prop == 'rni':
            return 'RNI'
        elif self.prop == 'pini':
            return 'PINI'
        elif self.prop == 'opini':
            return 'OPINI'
        assert(False)


    def parseArgs(self):

        idx = 0
        modifOrder = False
        checkBitwidth = False
        argv = sys.argv[1:]
        while idx < len(argv):
            arg = argv[idx]
            if arg == '-h' or arg == '--help':
                self.usage()
                sys.exit(0)
            elif arg == '-f' or arg == '--outfile':
                idx += 1
                self.outfile = argv[idx]
            elif arg == '-n' or arg == '--nb-shares':
                idx += 1
                self.nbShares = int(argv[idx])
            elif arg == '-o' or arg == '--order':
                idx += 1
                self.order = int(argv[idx])
                modifOrder = True
            elif arg == '-bw' or arg == '--bitwidth':
                idx += 1
                self.bitwidth = int(argv[idx])
                if int(argv[idx]) != 8:
                    checkBitwidth = True
            elif arg == '-p' or arg == '--prop':
                idx += 1
                self.prop = argv[idx]
            elif arg == '-m' or arg == '--mult-mode':
                self.multMode = True
                self.bitwidth = 8
            elif arg == '-nm' or arg == '--without-mult-mode':
                self.multMode = False
            elif arg == '-g' or arg == '--with-glitches':
                self.withGlitches = True
            elif arg == '-ng' or arg == '--without-glitches':
                self.withGlitches = False
            elif arg == '-fp' or arg == '--with-false-positive':
                self.noFalsePositive = False
            elif arg == '-nfp' or arg == '--without-false-positive':
                self.noFalsePositive = True
            elif arg == '-v' or arg == '--verbose':
                self.verbose = True
            elif arg == '-nv' or arg == '--no-verbose':
                self.verbose = False
            elif arg == '-t' or arg == '--output-target':
                idx += 1
                self.outputTarget = argv[idx]
            elif arg == '-r' or arg == '--with-rand':
                self.withAdditionalRand = True
            elif arg == '-nr' or arg == '--without-rand':
                self.withAdditionalRand = False
            else:
                print('*** Error: unrecognized option: %s' % arg, file = sys.stderr)
                self.usage()
                sys.exit(1)
            idx += 1

        if self.multMode and checkBitwidth:
            print('*** Error: the bitwidth should be equal to 8 when the multiplication mode is used')
            sys.exit(1)

        if not modifOrder:
            self.order = self.nbShares - 1

        if self.outfile == None:
            self.outfile = self.benchmark + '_gen_%d_shares.cpp' % self.nbShares
        
        if self.order >= self.nbShares:
            print('*** Error: the order of verification (%d) must be less than the number of shares (%d)' % (self.order, self.nbShares))
            sys.exit(1)
        
        if self.prop != 'ni' and self.prop != 'sni' and self.prop != 'tps' and self.prop != 'rni' and self.prop != 'pini' and self.prop != 'opini':
            print('*** Error: Unknown security property: %s' % self.prop)
            print('    Valid values are: \'ni\' (Non-Interference), \'sni\' (Strong Non-Interference), \'rni\' (Relaxed Non-Interference), \'pini\' (Probe-Isolating Non-Interference), \'opini\' (Output-PINI) and \'tps\' (Treshold Probing Security)')
            sys.exit(1)



    def globalContent(self, content):
        content += '''/* Copyright (C) 2026, Sorbonne Universite, LIP6
 * This file is part of the VerifMSI++ project, under the GPL v3.0 license
 * See https://www.gnu.org/licenses/gpl-3.0.en.html for license information
 * SPDX-License-Identifier: GPL-3.0-only
 * File generated by %s
 */

#include "verif_msi_pp.hpp"
#include "circuit.hpp"


''' % (self.currentScript)

        content += 'const char * benchmark = "%s";\n' % self.benchmark
        content += 'const int32_t nbShares = %d;\n' % self.nbShares
        content += 'GadgetParams params;\n'
        content += '// Used in the description of the circuit\n'
        content += 'int32_t & bitwidth = params.bitwidth;\n'
        content += '''

std::vector<Node *> getShares(Node & s, int32_t nbShares) {
    return getShares(params, s, nbShares);
}


HWElement & genericGmul(HWElement & child0, HWElement & child1) {
    return genericGmul(params, child0, child1);
}
'''
        return content


    def verifFunctionality(self, content, exps, exev):
        # The functionality check is made in verification(), called in check()
        self.exps = exps
        self.exev = exev
        return content


    def check(self, content, inputVars, outputVar):
        content += '\n'
        content += '    return verification(params, %s, %s, outputs, nbCheck);\n' % (self.exps, self.exev)
        content += '}\n'
        content += '\n'
        content += '\n'

        return content


    def initMain(self, content):
        content += '''int main(int argc, const char ** argv) {

    defaultParams(params);
    params.order = %d;
    params.specifiedOrder = 0; // generic in the order: the order is only limited by the number of shares
    params.nbShares = nbShares;
    params.secProp = %s;
    params.bitwidth = %d;
    params.withGlitches = %s;
    params.noFalsePositive = %s;
    params.multMode = %s;
    params.outputTarget = "%s";
    params.verbose = %s;
    params.description = "%s";
    params.generatorScript = "%s";
    params.article = "%s";

    parseArgs(params, argc, argv);
    displayConfig(params, benchmark, nbShares);

    int32_t nbCheck;
    int32_t nbLeak = %s_%d_shares(&nbCheck);
    std::cout << "# Total Nb. of expressions analysed: " << nbCheck << std::endl;
    std::cout << "# Total Nb. of potential leakages found: " << nbLeak << std::endl;

    if (params.backup != nullptr) {
        std::cout.rdbuf(params.backup);
        params.file.close();
    }

    return 0;
}

''' % (self.order, self.propPy2cpp(), self.bitwidth, self.withGlitches and 'true' or 'false', self.noFalsePositive and 'true' or 'false', self.multMode and 'true' or 'false', self.outputTarget, self.verbose and 'true' or 'false', self.descriptionFile, self.currentScript, self.article, self.benchmark, self.nbShares)

        return content






