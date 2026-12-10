// xLua SignatureLoader compatibility wrapper for ZLua.

using System;
using System.Security.Cryptography;

namespace XLua
{
    public class SignatureLoader
    {
        private readonly LuaEnv.CustomLoader _userLoader;
        private readonly RSACryptoServiceProvider _rsa;
        private readonly SHA1 _sha;

        public SignatureLoader(string publicKey, LuaEnv.CustomLoader loader)
        {
            _rsa = new RSACryptoServiceProvider();
            _rsa.ImportCspBlob(Convert.FromBase64String(publicKey));
            _sha = new SHA1CryptoServiceProvider();
            _userLoader = loader;
        }

        private byte[] LoadAndVerify(ref string filepath)
        {
            byte[] data = _userLoader(ref filepath);
            if (data == null)
            {
                return null;
            }

            if (data.Length < 128)
            {
                throw new InvalidProgramException(filepath + " length less than 128!");
            }

            byte[] sig = new byte[128];
            byte[] fileContent = new byte[data.Length - 128];
            Array.Copy(data, sig, 128);
            Array.Copy(data, 128, fileContent, 0, fileContent.Length);

            if (!_rsa.VerifyData(fileContent, _sha, sig))
            {
                throw new InvalidProgramException(filepath + " has invalid signature!");
            }

            return fileContent;
        }

        public static implicit operator LuaEnv.CustomLoader(SignatureLoader signatureLoader)
        {
            return signatureLoader.LoadAndVerify;
        }
    }
}
